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
#include <strings.h>
#include <ctype.h>
#include <wctype.h>
#include <errno.h>

#define  ELTN_CORE    1
#include "eltn.h"
#include "elexer.h"
#include "ebuffer.h"
#include "econv.h"
#include "ealloc.h"
#include "etokutil.h"
#include "ekeyset.h"

#define INIT_BUF_SIZE   512

typedef struct Stack_Frame Stack_Frame;

struct Stack_Frame {
    unsigned int depth;         /* should match the current depth */

    Key_Type key_type;
    char8_t* key;
    size_t keylen;
    unsigned int last_ikey;     /* for values without explicit keys */
    Key_Set* keys;
    Stack_Frame* next;
};

struct ELTN_Parser {
    intptr_t _reserved;
    ELTN_Pool* pool;
    ELTN_Buffer* buffer;
    ELTN_Lexer* lexer;

    /*
     * configuration
     */
    bool include_comments;

    /*
     * event state
     */
    ELTN_Event last_event;
    ELTN_Event event;
    char8_t* text;
    size_t text_len;
    char8_t* string;
    size_t string_len;
    size_t string_max;
    /*
     * Table stack
     */
    unsigned int depth;
    bool no_defs;
    Stack_Frame* top;
    /*
     * Error handling and reporting
     */
    ELTN_Error errcode;
    int errline;
    int errcolumn;
};

ELTN_API ELTN_Parser* ELTN_Parser_new() {
    return ELTN_Parser_new_with_pool(NULL);
}

ELTN_API ELTN_Parser* ELTN_Parser_new_with_pool(ELTN_Pool* pool) {
    ELTN_Parser* self = (ELTN_Parser *) ELTN_alloc(pool, sizeof(ELTN_Parser));

    if (self == NULL) {
        return NULL;
    }
    self->pool = pool;
    ELTN_Pool_retain(&(self->pool));

    self->buffer = ELTN_Buffer_new_with_pool(pool);
    if (self->buffer == NULL) {
        ELTN_Parser_free(self);
        return NULL;
    }
    self->lexer = ELTN_Lexer_new_with_pool(pool);
    if (self->lexer == NULL) {
        ELTN_Parser_free(self);
        return NULL;
    }
    ELTN_Lexer_set_char_source(self->lexer, ELTN_Buffer_next_char,
                               self->buffer);
    return self;
}

ELTN_API void ELTN_Parser_free(ELTN_Parser* self) {
    if (self == NULL) {
        return;
    }
    ELTN_Pool* h = self->pool;

    ELTN_Buffer_free(self->buffer);
    ELTN_Lexer_free(self->lexer);
    ELTN_free(h, self->string);
    while (self->top != NULL) {
        Stack_Frame* oldframe = self->top;

        self->top = oldframe->next;
        Key_Set_free(oldframe->keys);
        ELTN_free(h, oldframe->key);
        ELTN_free(h, oldframe);
    }
    ELTN_free(h, self);
    ELTN_Pool_release(&h);
}

ELTN_API ELTN_Buffer* ELTN_Parser_buffer(ELTN_Parser* self) {
    return self->buffer;
}

ELTN_API bool ELTN_Parser_include_comments(ELTN_Parser* self) {
    return self->include_comments;
}

ELTN_API void ELTN_Parser_set_include_comments(ELTN_Parser* self, bool b) {
    self->include_comments = b;
}

ELTN_API ssize_t ELTN_Parser_parse(ELTN_Parser* self, const char* text,
                                   size_t len) {
    ELTN_Buffer* src = ELTN_Parser_buffer(self);
    ssize_t result = ELTN_Buffer_write(src, text, len);

    ELTN_Buffer_close(src);
    return result;
}

ELTN_API ssize_t ELTN_Parser_read(ELTN_Parser* self, ELTN_Reader reader,
                                  void* state) {
    return ELTN_Buffer_read(self->buffer, reader, state);
}

ELTN_API bool ELTN_Parser_has_next(ELTN_Parser* self) {
    ELTN_Event ev = ELTN_Parser_event(self);

    return ev != ELTN_STREAM_END && ev != ELTN_ERROR;
}

ELTN_API ELTN_Event ELTN_Parser_event(ELTN_Parser* self) {
    return self->event;
}

ELTN_API unsigned int ELTN_Parser_depth(ELTN_Parser* self) {
    return self->depth;
}

ELTN_API void ELTN_Parser_current_key(ELTN_Parser* self,
                                      char** strptr, size_t* lenptr) {
    if (self->top == NULL) {
        ELTN_copy_c_string(self->pool, strptr, lenptr, (const char8_t*) "", 0);
    } else {
        // Take this, never-nesters!
        ELTN_copy_c_string(self->pool, strptr, lenptr,
                           self->top->key, self->top->keylen);
    }
}

ELTN_API bool ELTN_Parser_current_key_is_number(ELTN_Parser* self) {
    if (self->top == NULL) {
        return false;
    } else {
        return self->top->key_type == KEY_SET_NUMBER;
    }
}

ELTN_API void ELTN_Parser_text(ELTN_Parser* self, char** strptr,
                               size_t* sizeptr) {
    if (strptr == NULL || sizeptr == NULL) {
        return;
    }

    if (self->text == NULL) {
        ELTN_copy_c_string(self->pool, strptr, sizeptr, (const char8_t*)"", 0);
        return;
    }

    ELTN_copy_c_string(self->pool, strptr, sizeptr, self->text, self->text_len);
}

ELTN_API void ELTN_Parser_string(ELTN_Parser* self, char** strptr,
                                 size_t* sizeptr) {
    if (strptr == NULL || sizeptr == NULL) {
        return;
    }

    if (self->string == NULL) {
        ELTN_copy_c_string(self->pool, strptr, sizeptr, (const char8_t*)"", 0);
        return;
    }

    ELTN_copy_c_string(self->pool, strptr, sizeptr,
                       self->string, self->string_len);
}

ELTN_API void ELTN_Parser_free_string(ELTN_Parser* self, char* str) {
    ELTN_free(self->pool, str);
}

ELTN_API double ELTN_Parser_number(ELTN_Parser* self) {
    ELTN_Event ev = ELTN_Parser_event(self);

    switch (ev) {
    case ELTN_KEY_NUMBER:
    case ELTN_KEY_INTEGER:
    case ELTN_VALUE_NUMBER:
    case ELTN_VALUE_INTEGER:
        return strtod((const char *)self->string, NULL);
    default:
        return 0.0;
    }
}

ELTN_API long int ELTN_Parser_integer(ELTN_Parser* self) {
    ELTN_Event ev = ELTN_Parser_event(self);
    int base = 10;

    switch (ev) {
    case ELTN_KEY_NUMBER:
    case ELTN_KEY_INTEGER:
    case ELTN_VALUE_NUMBER:
    case ELTN_VALUE_INTEGER:
        if (strncasecmp((const char *)self->string, "0x", 2) == 0) {
            base = 16;
        }
        return strtol((const char *)self->string, NULL, base);
    default:
        return 0L;
    }
}

ELTN_API bool ELTN_Parser_boolean(ELTN_Parser* self) {
    ELTN_Event ev = ELTN_Parser_event(self);

    switch (ev) {
    case ELTN_VALUE_NIL:
    case ELTN_VALUE_FALSE:
        return false;
    default:
        return true;
    }
}

ELTN_API ELTN_Error ELTN_Parser_error_code(ELTN_Parser* self) {
    return self->errcode;
}

ELTN_API unsigned int ELTN_Parser_error_line(ELTN_Parser* self) {
    return self->errline;
}

ELTN_API unsigned int ELTN_Parser_error_column(ELTN_Parser* self) {
    return self->errcolumn;
}

/* ------------------------- ACTUAL PARSING CODE ------------------------ */

static void push_stack_frame(ELTN_Parser* self) {
    Stack_Frame* newframe =
        (Stack_Frame *) ELTN_alloc(self->pool, sizeof(Stack_Frame));
    newframe->depth = self->depth;
    newframe->key_type = KEY_SET_EMPTY;
    newframe->key = NULL;
    newframe->keylen = 0;
    newframe->last_ikey = 0;
    newframe->keys = Key_Set_new_with_pool(self->pool);
    newframe->next = self->top;

    self->top = newframe;
}

static void set_current_key(ELTN_Parser* self, ELTN_Event type,
                            const char8_t* key, size_t keylen) {
    Stack_Frame* topframe = self->top;

    ELTN_free(self->pool, topframe->key);
    if (type == ELTN_KEY_NUMBER || type == ELTN_KEY_INTEGER) {
        topframe->key_type = KEY_SET_NUMBER;
    } else {
        topframe->key_type = KEY_SET_STRING;
    }
    topframe->keylen = keylen;
    topframe->key = ELTN_alloc(self->pool, keylen + 2);
    memset(topframe->key, 0, keylen + 2);
    memcpy(topframe->key, key, keylen);
}

static void set_current_key_from_string(ELTN_Parser* self, ELTN_Event type) {
    set_current_key(self, type, self->string, self->string_len);
}

static void pop_stack_frame(ELTN_Parser* self) {
    Stack_Frame* oldframe = self->top;

    if (oldframe == NULL) {
        return;
    }
    self->top = oldframe->next;

    ELTN_free(self->pool, oldframe->key);
    Key_Set_free(oldframe->keys);
    ELTN_free(self->pool, oldframe);
}

static void signal_out_of_memory(ELTN_Parser* self) {
    self->event = ELTN_ERROR;
    self->errcode = ELTN_ERR_OUT_OF_MEMORY;
}

static void set_string_ref(ELTN_Parser* self, char8_t* str, size_t len) {
    if (str != NULL) {
        ELTN_free(self->pool, self->string);
        self->string = str;
        self->string_len = len;
        self->string_max = len;
        return;
    }
}

static bool set_string_copy(ELTN_Parser* self, char8_t* str, size_t len) {
    if (self->string == NULL || self->string_max <= len) {
        self->string = ELTN_realloc(self->pool, self->string, len + 1);
        if (self->string == NULL) {
            signal_out_of_memory(self);
            return false;
        }
        self->string_len = len;
        self->string_max = len + 1;
    }
    memset(self->string, 0, self->string_max);
    if (str == NULL) {
        self->string_len = 0;
    } else {
        memcpy(self->string, str, len);
        self->string_len = len;
    }
    return true;
}

static void capture_token_buffer(ELTN_Parser* self) {
    char8_t* tokstr = NULL;
    size_t toklen = 0;

    ELTN_Lexer_token_string(self->lexer, &tokstr, &toklen);
    ELTN_free(self->pool, self->text);
    self->text = tokstr;
    self->text_len = toklen;
}

static void set_event(ELTN_Parser* self, ELTN_Token token, ELTN_Event event) {
    char8_t* str = NULL;
    size_t len = 0;

    self->event = event;
    capture_token_buffer(self);
    switch (token) {
    case ELTN_TOKEN_STRING:
        ELTN_unescape_quoted_string(self->pool, self->text, self->text_len,
                                    &str, &len);
        if (str == NULL) {
            signal_out_of_memory(self);
            return;
        }
        set_string_ref(self, str, len);
        break;
    case ELTN_TOKEN_LONG_STRING:
        ELTN_unquote_long_string(self->pool, self->text, self->text_len, &str,
                                 &len);
        if (str == NULL) {
            signal_out_of_memory(self);
            return;
        }
        set_string_ref(self, str, len);
        break;
    case ELTN_TOKEN_COMMENT:
    case ELTN_TOKEN_LONG_COMMENT:
        ELTN_trim_comment(self->pool, self->text, self->text_len, &str, &len);
        if (str == NULL) {
            signal_out_of_memory(self);
            return;
        }
        set_string_ref(self, str, len);
        break;
    default:
        if (!set_string_copy(self, self->text, self->text_len)) {
            signal_out_of_memory(self);
            return;
        }
        break;
    }
}

static void signal_error(ELTN_Parser* self,
                           ELTN_Error error, int line, int column) {
    self->event = ELTN_ERROR;
    capture_token_buffer(self);
    set_string_copy(self, self->text, self->text_len);
    self->errcode = error;
    self->errline = line;
    self->errcolumn = column;
}

static void signal_error_token(ELTN_Parser* self, ELTN_Token token, int line,
                               int column) {
    ELTN_Error error;

    if (token == ELTN_TOKEN_INVALID) {
        error = ELTN_ERR_INVALID_TOKEN;
    } else if (token == ELTN_TOKEN_EOF) {
        error = ELTN_ERR_STREAM_END;
    } else if (token == ELTN_TOKEN_ERROR) {
        /*
         * TODO: Be more specific
         */
        error = ELTN_ERR_UNKNOWN;
    } else {
        error = ELTN_ERR_UNEXPECTED_TOKEN;
    }
    signal_error(self, error, line, column);
}


static ELTN_Token next_token(ELTN_Parser* self, int* lineptr, int* columnptr) {
    ELTN_Token nextToken =
        ELTN_Lexer_next_token(self->lexer, lineptr, columnptr);
    while (nextToken == ELTN_TOKEN_COMMENT ||
           nextToken == ELTN_TOKEN_LONG_COMMENT) {
        /*
         * TODO: Something like this:
         *
         * if (ELTN_Parser_include_comments(self)) {
         *     enqueue_event(self, ELTN_COMMENT, token, lineptr, columnptr);
         *     continue;
         * }
         */
        nextToken = ELTN_Lexer_next_token(self->lexer, lineptr, columnptr);
    }
    return nextToken;
}

static bool expect_value(ELTN_Parser* self, ELTN_Token token) {
    ELTN_Event oldevent;
    char8_t* oldstr;
    size_t oldstrlen;

    switch (token) {
    case ELTN_TOKEN_STRING:
        set_event(self, token, ELTN_VALUE_STRING);
        return true;
    case ELTN_TOKEN_LONG_STRING:
        set_event(self, token, ELTN_VALUE_STRING);
        return true;
    case ELTN_TOKEN_NUMBER:
        set_event(self, token, ELTN_VALUE_NUMBER);
        return true;
    case ELTN_TOKEN_INTEGER:
        set_event(self, token, ELTN_VALUE_INTEGER);
        return true;
    case ELTN_TOKEN_BOOLEAN_TRUE:
        set_event(self, token, ELTN_VALUE_TRUE);
        return true;
    case ELTN_TOKEN_BOOLEAN_FALSE:
        set_event(self, token, ELTN_VALUE_FALSE);
        return true;
    case ELTN_TOKEN_NIL:
        set_event(self, token, ELTN_VALUE_NIL);
        return true;
    case ELTN_TOKEN_CURLY_OPEN:
        /*
         * Save previous key to set as the current key
         */
        oldevent = self->event;
        ELTN_copy_string(self->pool, &oldstr, &oldstrlen, self->string,
                         self->string_len);

        set_event(self, token, ELTN_TABLE_START);
        self->depth++;
        push_stack_frame(self);
        set_current_key(self, oldevent, oldstr, oldstrlen);
        ELTN_free(self->pool, oldstr);
        return true;
    default:
        return false;
    }
    return false;
}

static void check_duplicate_key(ELTN_Parser* self, Key_Type type, int* lineptr,
                                int* colptr) {
    if (self->top != NULL) {
        if (Key_Set_has_key(self->top->keys, type, self->string,
                            self->string_len)) {
            signal_error(self, ELTN_ERR_DUPLICATE_KEY, *lineptr, *colptr);
            return;
        }
        Key_Set_add_key(self->top->keys, type, self->string, self->string_len);
    }
}

static bool expect_new_entry(ELTN_Parser* self, ELTN_Token token, int* lineptr,
                             int* colptr) {
    if (token == ELTN_TOKEN_NAME) {
        set_event(self, token, ELTN_KEY_STRING);
        check_duplicate_key(self, KEY_SET_STRING, lineptr, colptr);
        set_current_key_from_string(self, ELTN_KEY_STRING);
        return true;
    }
    if (token == ELTN_TOKEN_SQUARE_OPEN) {
        // a non-identifier key
        token = next_token(self, lineptr, colptr);
        switch (token) {
        case ELTN_TOKEN_STRING:
        case ELTN_TOKEN_LONG_STRING:
            set_event(self, token, ELTN_KEY_STRING);
            check_duplicate_key(self, KEY_SET_STRING, lineptr, colptr);
            set_current_key_from_string(self, ELTN_KEY_STRING);
            break;
        case ELTN_TOKEN_NUMBER:
            set_event(self, token, ELTN_KEY_NUMBER);
            check_duplicate_key(self, KEY_SET_NUMBER, lineptr, colptr);
            set_current_key_from_string(self, ELTN_KEY_NUMBER);
            break;
        case ELTN_TOKEN_INTEGER:
            set_event(self, token, ELTN_KEY_INTEGER);
            check_duplicate_key(self, KEY_SET_NUMBER, lineptr, colptr);
            set_current_key_from_string(self, ELTN_KEY_INTEGER);
            break;
        default:
            return false;
        }
        token = next_token(self, lineptr, colptr);
        if (token != ELTN_TOKEN_SQUARE_CLOSE) {
            signal_error(self, ELTN_ERR_UNEXPECTED_TOKEN, *lineptr, *colptr);
        }
        return true;
    }
    // Maybe values with implicit indexes?
    bool result = expect_value(self, token);

    if (result && self->top != NULL) {
        char8_t keystr[128];
        size_t keylen;

        self->top->last_ikey++;

        keylen = snprintf((char *)keystr, sizeof(keystr), "%d",
                          self->top->last_ikey);

        set_current_key(self, ELTN_KEY_INTEGER, keystr, keylen);
    }
    return result;
}

static bool expect_table_start(ELTN_Parser* self, ELTN_Token token) {
    if (token == ELTN_TOKEN_CURLY_OPEN) {
        set_event(self, token, ELTN_TABLE_START);
        self->depth++;
        push_stack_frame(self);
        return true;
    }
    return false;
}

static bool expect_table_end(ELTN_Parser* self, ELTN_Token token) {
    if (token == ELTN_TOKEN_CURLY_CLOSE && self->depth > 0) {
        set_event(self, token, ELTN_TABLE_END);
        self->depth--;
        pop_stack_frame(self);
        return true;
    }
    return false;
}

static bool expect_new_definition(ELTN_Parser* self, ELTN_Token token,
                                  int* lineptr, int* colptr) {
    while (token == ELTN_TOKEN_SEMICOLON) {
        token = next_token(self, lineptr, colptr);
    }
    if (token == ELTN_TOKEN_NAME) {
        set_event(self, token, ELTN_DEF_NAME);
        if (self->top == NULL) {
            push_stack_frame(self);
        }
        set_current_key_from_string(self, ELTN_DEF_NAME);
        return true;
    }
    return false;
}

static bool expect_stream_end(ELTN_Parser* self, ELTN_Token token,
                              int* lineptr, int* colptr) {
    while (token == ELTN_TOKEN_SEMICOLON) {
        token = next_token(self, lineptr, colptr);
    }
    if (token == ELTN_TOKEN_EOF) {
        set_event(self, token, ELTN_STREAM_END);
        return true;
    }
    return false;
}

ELTN_API void ELTN_Parser_next(ELTN_Parser* self) {
    ELTN_Token token;
    int line, column;

    if (self->event != ELTN_COMMENT) {
        self->last_event = self->event;
    }

    token = next_token(self, &line, &column);

    switch (self->last_event) {
    case ELTN_STREAM_START:
        // expect either a definition name or a new table (or a comment)
        if (expect_table_start(self, token)) {
            self->no_defs = true;
            return;
        } else if (expect_new_definition(self, token, &line, &column)) {
            return;
        } else if (expect_stream_end(self, token, &line, &column)) {
            return;
        } else {
            signal_error_token(self, token, line, column);
        }
        break;
    case ELTN_COMMENT:
        // check what the previous (non-comment) event was ...
        ELTN_Parser_next(self);
        break;
    case ELTN_DEF_NAME:
    case ELTN_KEY_STRING:
    case ELTN_KEY_NUMBER:
    case ELTN_KEY_INTEGER:
        // expect a value for this key or a table start
        if (token != ELTN_TOKEN_EQUALS) {
            signal_error_token(self, token, line, column);
            return;
        }
        token = next_token(self, &line, &column);
        if (expect_value(self, token)) {
            return;
        } else {
            signal_error_token(self, token, line, column);
        }
        break;
    case ELTN_TABLE_END:
    case ELTN_VALUE_STRING:
    case ELTN_VALUE_NUMBER:
    case ELTN_VALUE_INTEGER:
    case ELTN_VALUE_TRUE:
    case ELTN_VALUE_FALSE:
    case ELTN_VALUE_NIL:
        if (self->depth == 0) {
            if (!self->no_defs
                && expect_new_definition(self, token, &line, &column)) {
                return;
            } else if (expect_stream_end(self, token, &line, &column)) {
                return;
            } else {
                signal_error_token(self, token, line, column);
            }
        } else if (token == ELTN_TOKEN_COMMA || token == ELTN_TOKEN_SEMICOLON) {
            // bypass the (required) separator, unless this is the top level
            // TODO: only semicolons or nothing at the definition level
            token = next_token(self, &line, &column);
            if (expect_new_entry(self, token, &line, &column)) {
                return;
            } else if (expect_table_end(self, token)) {
                return;
            } else {
                signal_error_token(self, token, line, column);
            }
        } else {
            if (expect_table_end(self, token)) {
                return;
            } else {
                signal_error_token(self, token, line, column);
            }
        }
        break;
    case ELTN_TABLE_START:
        // expect new keys or values, or a table end
        if (expect_new_entry(self, token, &line, &column)) {
            return;
        } else if (expect_table_end(self, token)) {
            return;
        } else {
            signal_error_token(self, token, line, column);
        }
        break;
    case ELTN_STREAM_END:
    case ELTN_ERROR:
        // expect nothing: we're at an end state
        break;
    }
}
