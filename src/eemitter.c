/*****************************************************************************
 *
 * Copyright 2025 Frank Mitchell
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 *
 ****************************************************************************/

#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <errno.h>

#define  ELTN_CORE	1
#include "eltn.h"
#include "ealloc.h"
#include "ekeyset.h"
#include "etokutil.h"
#include "estrbuf.h"

#define INIT_BUFFER_SIZE   1024

#define PRETTY_PRINT_DEFAULT    true
#define INDENT_DEFAULT          4

/**************************** ELTN_Emitter ***********************************/

typedef struct Node Node;
typedef struct Key_Stack_Frame Key_Stack_Frame;

struct Node {
    Node* next;
    Node* prev;
    ELTN_Event event;
    char* string;
    size_t strlen;
    unsigned int depth;
};

struct Key_Stack_Frame {
    Key_Stack_Frame* next;
    Key_Stack_Frame* prev;
    char8_t* last_key;
    size_t last_key_size;
    Key_Set* keys;
    unsigned int depth;
    unsigned int last_implicit_key;
    bool is_def_table;
};

struct ELTN_Emitter {
    intptr_t _reserved;
    ELTN_Pool* pool;
    /*
     * configuration
     */
    bool pretty_print;
    unsigned int indent;
    /*
     * state
     */
    Node* first;
    Node* last;
    Key_Stack_Frame* top;
    Key_Stack_Frame* bottom;
    unsigned int depth;
    ELTN_Error error_code;
    char8_t* error_path;
    size_t error_path_len;
};

ELTN_API void ELTN_Emitter_free(ELTN_Emitter* self) {
    ELTN_Pool* h = self->pool;

    self->last = NULL;
    while (self->first != NULL) {
        Node* oldnode = self->first;

        self->first = oldnode->next;

        ELTN_free(h, oldnode->string);
        ELTN_free(h, oldnode);
    }
    while (self->top != NULL) {
        Key_Stack_Frame* oldframe = self->top;

        self->top = self->top->next;

        Key_Set_free(oldframe->keys);
        if (oldframe->last_key != NULL) {
            ELTN_free(h, oldframe->last_key);
        }
        ELTN_free(h, oldframe);
    }
    ELTN_free(h, self->error_path);
    ELTN_free(h, self);
    ELTN_Pool_release(&h);
}

ELTN_API ELTN_Emitter* ELTN_Emitter_new() {
    return ELTN_Emitter_new_with_pool(NULL);
}

ELTN_API ELTN_Emitter* ELTN_Emitter_new_with_pool(ELTN_Pool* pool) {
    ELTN_Emitter* result =
        (ELTN_Emitter *) ELTN_alloc(pool, sizeof(ELTN_Emitter));

    if (result == NULL) {
        return NULL;
    }
    result->pool = pool;
    ELTN_Pool_retain(&(result->pool));
    /*
     * Properties
     */
    result->pretty_print = PRETTY_PRINT_DEFAULT;
    result->indent = INDENT_DEFAULT;
    /*
     * Current state
     */
    result->first = NULL;
    result->last = NULL;
    result->top = NULL;
    result->bottom = NULL;
    result->depth = 0;
    /*
     * Error reporting
     */
    result->error_code = ELTN_OK;
    result->error_path = NULL;
    result->error_path_len = 0;
    return result;
}

static bool is_key(ELTN_Event e) {
    switch (e) {
    case ELTN_DEF_NAME:
    case ELTN_KEY_STRING:
    case ELTN_KEY_NUMBER:
    case ELTN_KEY_INTEGER:
        return true;
    default:
        return false;
    }
}

static void add_node(ELTN_Emitter* self, ELTN_Event event,
                     const char* string, size_t strsiz) {
    // create node
    Node* newnode = ELTN_alloc(self->pool, sizeof(Node));

    newnode->event = event;
    newnode->depth = self->depth;
    newnode->strlen = strsiz;
    newnode->string = ELTN_alloc(self->pool, strsiz + 1);
    strncpy(newnode->string, string, strsiz);

    // add to last node of linked list
    if (self->first == NULL) {
        newnode->next = NULL;
        newnode->prev = NULL;
        self->first = newnode;
        self->last = newnode;
    } else {
        newnode->next = NULL;
        newnode->prev = self->last;
        self->last->next = newnode;
        self->last = newnode;
    }
}

static void push_stack(ELTN_Emitter* self) {
    // push new frame onto top of stack
    Key_Stack_Frame* newframe = ELTN_alloc(self->pool, sizeof(Key_Stack_Frame));

    newframe->depth = self->depth;
    newframe->last_key = NULL;
    newframe->last_key_size = 0;
    newframe->keys = Key_Set_new_with_pool(self->pool);
    newframe->last_implicit_key = 0;
    newframe->is_def_table = false;

    newframe->next = self->top;
    newframe->prev = NULL;
    if (self->top != NULL) {
        self->top->prev = newframe;
    }
    self->top = newframe;
    if (self->bottom == NULL) {
        self->bottom = newframe;
    }
}

static void pop_stack(ELTN_Emitter* self) {
    Key_Stack_Frame* oldframe = self->top;

    if (oldframe == NULL) {
        return;
    }
    // pop frame onto top of stack
    self->top = oldframe->next;
    if (self->top != NULL) {
        self->top->prev = NULL;
    } else {
        self->bottom = NULL;
    }

    // free space of oldframe
    Key_Set_free(oldframe->keys);
    if (oldframe->last_key != NULL) {
        ELTN_free(self->pool, oldframe->last_key);
    }
    ELTN_free(self->pool, oldframe);
}

static void set_last_key(ELTN_Emitter* self, const char* key, size_t keylen) {
    char8_t* copystr;
    size_t copysiz;

    if (self->top != NULL) {
        ELTN_copy_string(self->pool, &copystr, &copysiz,
                         (const char8_t *)key, keylen);
        if (self->top->last_key != NULL) {
            ELTN_free(self->pool, self->top->last_key);
        }
        self->top->last_key = copystr;
        self->top->last_key_size = copysiz;
    }
}

static void copy_path(ELTN_Emitter* self, ELTN_Pool* pool, char8_t** strptr,
                      size_t* lenptr) {
    String_Buffer* path = String_Buffer_new_with_pool(pool);
    bool first = true;

    for (Key_Stack_Frame * f = self->bottom; f != NULL; f = f->prev) {
        if (f->last_key != NULL) {
            if (f->last_key[0] != '[' && !first) {
                String_Buffer_append_char(path, '.');
            }
            String_Buffer_append_string(path, (const char *)f->last_key,
                                        f->last_key_size);
            first = false;
        }
    }
    String_Buffer_to_string(path, (char **)strptr, lenptr);
    String_Buffer_free(path);
}

static bool has_error(ELTN_Emitter* self) {
    return self->error_code != ELTN_OK;
}

static void raise_error(ELTN_Emitter* self, ELTN_Error errcode) {
    // TODO: Should this be an error list?
    if (self->error_code == ELTN_OK) {
        self->error_code = errcode;
        copy_path(self, self->pool, &(self->error_path),
                  &(self->error_path_len));
    }
}

static bool handle_possible_sequence(ELTN_Emitter* self) {
    char buffer[INIT_BUFFER_SIZE];

    if (self->last != NULL && !is_key(self->last->event) && self->top != NULL) {
        /*
         * If not preceded by a key, the node for a VALUE is
         * part of an implicit sequence in the table.
         * Treat this key *almost* like an explicit key.
         */
        int newkey = ++(self->top->last_implicit_key);
        size_t len;

        memset(buffer, 0, sizeof(buffer));
        len = snprintf(buffer, sizeof(buffer), "%d", newkey);
        if (Key_Set_has_key
            (self->top->keys, KEY_SET_NUMBER, (const char8_t *)buffer, len)) {
            raise_error(self, ELTN_ERR_DUPLICATE_KEY);
            return false;
        }
        Key_Set_add_key(self->top->keys, KEY_SET_NUMBER,
                        (const char8_t *)buffer, len);
        len = snprintf(buffer, sizeof(buffer), "[%d]", newkey);
        set_last_key(self, buffer, len);

    }
    return true;
}

static bool last_node_was_key(ELTN_Emitter* self) {
    return (self->last != NULL && is_key(self->last->event));
}

static bool handle_irregular_keys(ELTN_Emitter* self, const char* s,
                                  size_t length) {
    // check that the preceding Node is not another key (unqualified error)
    if (last_node_was_key(self)) {
        raise_error(self, ELTN_ERR_KEY_WITHOUT_VALUE);
        return false;
    }
    // check that name isn't a duplicate key (unqualified error)
    if (Key_Set_has_key(self->top->keys, KEY_SET_STRING,
                        (const char8_t *)s, length)) {
        raise_error(self, ELTN_ERR_DUPLICATE_KEY);
        return false;
    }

    Key_Set_add_key(self->top->keys, KEY_SET_STRING, (const char8_t *)s,
                    length);
    return true;
}

ELTN_API bool ELTN_Emitter_def_name(ELTN_Emitter* self, const char* n,
                                    size_t length) {
    char buffer[length + 4];

    if (has_error(self)) {
        return false;
    }

    if (self->top == NULL) {
        push_stack(self);
        self->top->is_def_table = true;
    }
    // check that name is an identifier (unqualified error)
    if (!ELTN_is_name(n)) {
        raise_error(self, ELTN_ERR_INVALID_TOKEN);
        return false;
    }
    // check that string is not a keyword (unqualified error)
    if (ELTN_is_keyword(n)) {
        raise_error(self, ELTN_ERR_INVALID_TOKEN);
        return false;
    }
    // handle redundant and duplicate keys
    if (!handle_irregular_keys(self, n, length)) {
        return false;
    }
    // check that we are at the top level (BAD form but let's say not an error).
    if (!self->top->is_def_table) {
        return ELTN_Emitter_key_string(self, n, length);
    }

    snprintf(buffer, sizeof(buffer), "%s = ", n);
    add_node(self, ELTN_DEF_NAME, buffer, strlen(buffer));
    set_last_key(self, n, length);
    Key_Set_add_key(self->top->keys, KEY_SET_STRING,
                    (const char8_t *)n, length);
    return true;
}

ELTN_API bool ELTN_Emitter_key_string(ELTN_Emitter* self, const char* s,
                                      size_t len) {
    if (has_error(self)) {
        return false;
    }
    // handle redundant and duplicate keys
    if (!handle_irregular_keys(self, s, len)) {
        return false;
    }
    // check that key is not a keyword (must be quoted)
    if (ELTN_is_name_string(s, len) && !ELTN_is_keyword_string(s, len)) {
        char buffer[len + 4];

        memset(buffer, 0, sizeof(buffer));
        snprintf(buffer, sizeof(buffer), "%*s = ", (int)len, s);
        add_node(self, ELTN_KEY_STRING, buffer, strlen(buffer));
        set_last_key(self, s, len);
    } else {
        String_Buffer* outbuf = String_Buffer_new_with_pool(self->pool);
        char8_t* quoted_string;
        char* outstr;
        size_t quoted_length, outlen;

        ELTN_quote_string(self->pool, (const char8_t *)s, len,
                          &quoted_string, &quoted_length);

        if (quoted_string[0] == '[') {
            String_Buffer_append_string(outbuf, "[ ", 2);
            String_Buffer_append_string(outbuf, (const char *)quoted_string,
                                        quoted_length);
            String_Buffer_append_string(outbuf, " ]", 2);
        } else {
            String_Buffer_append_char(outbuf, '[');
            String_Buffer_append_string(outbuf, (const char *)quoted_string,
                                        quoted_length);
            String_Buffer_append_char(outbuf, ']');
        }
        String_Buffer_append_string(outbuf, " = ", 3);
        String_Buffer_to_string(outbuf, (char **)&outstr, &outlen);

        if (String_Buffer_memory_error(outbuf)) {
            raise_error(self, ELTN_ERR_OUT_OF_MEMORY);
            return false;
        }
        add_node(self, ELTN_KEY_STRING, outstr, outlen);
        set_last_key(self, outstr, outlen - 3);

        ELTN_free(self->pool, quoted_string);
        ELTN_free(self->pool, outstr);
        String_Buffer_free(outbuf);
    }
    return true;
}

ELTN_API bool ELTN_Emitter_key_number(ELTN_Emitter* self, double n) {
    char buffer[INIT_BUFFER_SIZE];
    size_t bufferlen;

    if (has_error(self)) {
        return false;
    }

    memset(buffer, 0, sizeof(buffer));
    bufferlen = snprintf(buffer, sizeof(buffer) - 1, "%g", n);

    // handle redundant and duplicate keys
    if (!handle_irregular_keys(self, buffer, bufferlen)) {
        return false;
    }
    // format the number with "[" ... "]" for a non-name key 
    memset(buffer, 0, sizeof(buffer));
    snprintf(buffer, sizeof(buffer) - 1, "[%g] = ", n);
    bufferlen = strlen(buffer);
    add_node(self, ELTN_KEY_NUMBER, buffer, bufferlen);
    set_last_key(self, buffer, bufferlen - 3);
    return true;
}

ELTN_API bool ELTN_Emitter_key_integer(ELTN_Emitter* self, long int i) {
    char buffer[INIT_BUFFER_SIZE];
    size_t bufferlen;

    if (has_error(self)) {
        return false;
    }

    memset(buffer, 0, sizeof(buffer));
    bufferlen = snprintf(buffer, sizeof(buffer) - 1, "%ld", i);

    // handle redundant and duplicate keys
    if (!handle_irregular_keys(self, buffer, bufferlen)) {
        return false;
    }
    // format the number with "[" ... "]" for a non-name key 
    memset(buffer, 0, sizeof(buffer));
    snprintf(buffer, sizeof(buffer) - 1, "[%ld] = ", i);
    bufferlen = strlen(buffer);
    add_node(self, ELTN_KEY_INTEGER, buffer, bufferlen);
    set_last_key(self, buffer, bufferlen - 3);
    return true;
}

ELTN_API bool ELTN_Emitter_value_string(ELTN_Emitter* self, const char* s,
                                        size_t len) {
    String_Buffer* buffer;
    char sep = (self->depth == 0) ? ';' : ',';
    char* quoted_string;
    char* full_string;
    size_t quoted_length, full_length;

    if (has_error(self)) {
        return false;
    }

    if (!handle_possible_sequence(self)) {
        return false;
    }

    ELTN_quote_string(self->pool, (const char8_t *)s, len,
                      (char8_t **) & quoted_string, &quoted_length);

    buffer = String_Buffer_new_with_pool(self->pool);
    String_Buffer_append_string(buffer, quoted_string, quoted_length);
    String_Buffer_append_char(buffer, sep);
    String_Buffer_to_string(buffer, &full_string, &full_length);
    add_node(self, ELTN_VALUE_STRING, full_string, full_length);
    ELTN_free(self->pool, quoted_string);
    ELTN_free(self->pool, full_string);
    return true;
}

ELTN_API bool ELTN_Emitter_value_number(ELTN_Emitter* self, double n) {
    char buffer[INIT_BUFFER_SIZE];
    char sep = (self->depth == 0) ? ';' : ',';

    if (has_error(self)) {
        return false;
    }

    if (!handle_possible_sequence(self)) {
        return false;
    }

    memset(buffer, 0, sizeof(buffer));
    snprintf(buffer, sizeof(buffer) - 1, "%g%c", n, sep);
    add_node(self, ELTN_VALUE_NUMBER, buffer, strlen(buffer));
    return true;
}

ELTN_API bool ELTN_Emitter_value_integer(ELTN_Emitter* self, long int i) {
    char buffer[INIT_BUFFER_SIZE];
    char sep = (self->depth == 0) ? ';' : ',';

    if (has_error(self)) {
        return false;
    }

    if (!handle_possible_sequence(self)) {
        return false;
    }

    memset(buffer, 0, sizeof(buffer));
    snprintf(buffer, sizeof(buffer) - 1, "%ld%c", i, sep);
    add_node(self, ELTN_VALUE_INTEGER, buffer, strlen(buffer));
    return true;
}

ELTN_API bool ELTN_Emitter_value_boolean(ELTN_Emitter* self, bool b) {
    char buffer[INIT_BUFFER_SIZE];
    char sep = (self->depth == 0) ? ';' : ',';

    if (has_error(self)) {
        return false;
    }

    if (!handle_possible_sequence(self)) {
        return false;
    }

    memset(buffer, 0, sizeof(buffer));
    if (b) {
        snprintf(buffer, sizeof(buffer) - 1, "true%c", sep);
        add_node(self, ELTN_VALUE_TRUE, buffer, strlen(buffer));
    } else {
        snprintf(buffer, sizeof(buffer) - 1, "false%c", sep);
        add_node(self, ELTN_VALUE_FALSE, buffer, strlen(buffer));
    }
    return true;
}

ELTN_API bool ELTN_Emitter_value_nil(ELTN_Emitter* self) {
    char buffer[INIT_BUFFER_SIZE];
    char sep = (self->depth == 0) ? ';' : ',';

    if (has_error(self)) {
        return false;
    }

    if (!handle_possible_sequence(self)) {
        return false;
    }

    memset(buffer, 0, sizeof(buffer));
    snprintf(buffer, sizeof(buffer) - 1, "nil%c", sep);
    add_node(self, ELTN_VALUE_NIL, buffer, strlen(buffer));
    return true;
}

ELTN_API bool ELTN_Emitter_table_start(ELTN_Emitter* self) {
    if (has_error(self)) {
        return false;
    }

    add_node(self, ELTN_TABLE_START, "{", 1);
    self->depth++;
    push_stack(self);
    return true;
}

ELTN_API bool ELTN_Emitter_table_end(ELTN_Emitter* self) {
    char sep;
    char buffer[INIT_BUFFER_SIZE];

    if (has_error(self)) {
        return false;
    }
    // check that the preceding Node is not another key (unqualified error)
    if (last_node_was_key(self)) {
        raise_error(self, ELTN_ERR_UNEXPECTED_TOKEN);
        return false;
    }
    // if at the top level, an ELTN_TABLE_END would close nothing
    if (self->depth == 0) {
        raise_error(self, ELTN_ERR_UNEXPECTED_TOKEN);
        return false;
    }

    self->depth--;
    memset(buffer, 0, sizeof(buffer));
    sep = (self->depth == 0) ? ';' : ',';
    snprintf(buffer, sizeof(buffer), "}%c", sep);
    add_node(self, ELTN_TABLE_END, buffer, 2);
    pop_stack(self);
    return true;
}

ELTN_API bool ELTN_Emitter_comment(ELTN_Emitter* self, const char* s,
                                   size_t len) {
    char8_t* outstr;
    size_t outlen;

    if (has_error(self)) {
        return false;
    }

    ELTN_format_comment(self->pool, (const char8_t *)s, len, &outstr, &outlen);
    add_node(self, ELTN_COMMENT, (const char *)outstr, outlen);
    ELTN_free(self->pool, outstr);
    return true;
}

/*----------------------------- Queries ----------------------------------*/

ELTN_API unsigned int ELTN_Emitter_current_depth(ELTN_Emitter* self) {
    return self->depth;
}

ELTN_API void ELTN_Emitter_current_path(ELTN_Emitter* self, char** strptr,
                                        size_t* lenptr) {
    copy_path(self, self->pool, (char8_t **)strptr, lenptr);
}

ELTN_API ELTN_Error ELTN_Emitter_error_code(ELTN_Emitter* self) {
    return self->error_code;
}

ELTN_API void ELTN_Emitter_error_path(ELTN_Emitter* self, char** strptr,
                                      size_t* lenptr) {
    if (self->error_path == NULL) {
        ELTN_copy_c_string(self->pool, strptr, lenptr, (const char8_t*)"", 0);
    } else {
        ELTN_copy_c_string(self->pool, strptr, lenptr, self->error_path,
                           self->error_path_len);
    }
}

ELTN_API void ELTN_Emitter_free_string(ELTN_Emitter* self, char* str) {
    ELTN_free(self->pool, str);
}

ELTN_API void ELTN_Emitter_clear_error(ELTN_Emitter* self) {
    self->error_code = ELTN_OK;
    ELTN_free(self->pool, self->error_path);
    self->error_path = NULL;
}

/*----------------------------- Properties -----------------------------*/

ELTN_API bool ELTN_Emitter_pretty_print(ELTN_Emitter* self) {
    return self->pretty_print;
}

ELTN_API void ELTN_Emitter_set_pretty_print(ELTN_Emitter* self, bool pretty) {
    self->pretty_print = pretty;
}

ELTN_API unsigned int ELTN_Emitter_indent(ELTN_Emitter* self) {
    return self->indent;
}

ELTN_API void ELTN_Emitter_set_indent(ELTN_Emitter* self, unsigned int indent) {
    self->indent = indent;
}

/*------------------------------ Writing ----------------------------------*/

typedef struct Length_Buffer {
    size_t length;
} Length_Buffer;

static int Length_Writer(void* state, const char* text, size_t size,
                         size_t* nwriteptr) {
    Length_Buffer* buffer = (Length_Buffer *) state;

    (void) text;

    buffer->length += size;
    (*nwriteptr) = size;
    return 0;
}

ELTN_API ssize_t ELTN_Emitter_length(ELTN_Emitter* self) {
    Length_Buffer buffer = { 0L };

    return ELTN_Emitter_write(self, Length_Writer, &buffer);
}

static int String_Buffer_Writer(void* state, const char* text, size_t size,
                                size_t* nwriteptr) {
    String_Buffer* strbuf = (String_Buffer *) state;

    String_Buffer_append_string(strbuf, text, size);
    (*nwriteptr) = size;
    return 0;
}

ELTN_API void ELTN_Emitter_write_string(ELTN_Emitter* self, char** strptr,
                                        size_t* lenptr) {
    ssize_t nwritten;
    String_Buffer* buffer;

    if (strptr == NULL || lenptr == NULL || self == NULL) {
        return;
    }

    buffer = String_Buffer_new_with_pool(self->pool);
    nwritten = ELTN_Emitter_write(self, String_Buffer_Writer, buffer);
    if (nwritten < 0 && self->error_code == ELTN_OK) {
        self->error_code = ELTN_ERR_UNKNOWN;
    }

    String_Buffer_to_string(buffer, strptr, lenptr);
    String_Buffer_free(buffer);
}

static void repeat(ELTN_Pool* h, char c, unsigned int reps,
                   char** strptr, size_t* sizptr) {
    String_Buffer* result = String_Buffer_new_with_pool(h);

    for (unsigned int i = 0; i < reps; i++) {
        String_Buffer_append_char(result, c);
    }
    String_Buffer_to_string(result, strptr, sizptr);
    String_Buffer_free(result);
}

static bool end_of_line(ELTN_Event event) {
    switch (event) {
    case ELTN_DEF_NAME:
    case ELTN_KEY_STRING:
    case ELTN_KEY_NUMBER:
    case ELTN_KEY_INTEGER:
        return false;
    default:
        return true;
    }
}

ELTN_API ssize_t ELTN_Emitter_write(ELTN_Emitter* self, ELTN_Writer writer,
                                    void* state) {
    ssize_t total_bytes = 0;
    size_t nwrite = 0;
    int error = 0;
    ELTN_Event last_event = ELTN_STREAM_START;

    if (self == NULL || writer == NULL) {
        return -1;
    }
    // Assemble contents from stored events and flags
    for (Node * node = self->first; node != NULL; node = node->next) {

        if (ELTN_Emitter_pretty_print(self) && end_of_line(last_event)) {
            unsigned int spaces = node->depth * ELTN_Emitter_indent(self);
            char* space_str = NULL;
            size_t space_siz = 0;

            repeat(self->pool, ' ', spaces, &space_str, &space_siz);

            error = writer(state, space_str, space_siz, &nwrite);
            if (error) {
                break;
            }
            total_bytes += nwrite;

            ELTN_free(self->pool, space_str);
        }
        error = writer(state, (char *)node->string, node->strlen, &nwrite);
        if (error) {
            break;
        }
        total_bytes += nwrite;
        if (ELTN_Emitter_pretty_print(self)
            && end_of_line(node->event)
            && node->string[node->strlen - 1] != '\n') {
            error = writer(state, "\n", 1, &nwrite);
            if (error) {
                break;
            }
            total_bytes += nwrite;
        }
        last_event = node->event;
    }
    if (error == 0) {
        error = writer(state, "", 0, &nwrite);
    }
    if (error != 0) {
        // TODO: distinguish errno codes
        raise_error(self, ELTN_ERR_UNKNOWN);
    }
    return error == 0 ? total_bytes : -1;
}
