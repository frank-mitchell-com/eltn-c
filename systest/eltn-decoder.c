/*
 * Copyright 2027 Frank Mitchell
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */

#include <stdlib.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include "eltn.h"

#define INIT_BUFFER_SIZE   256

#define MAX(a, b)   (((a) > (b)) ? (a) : (b))


typedef enum Arg_Type {
    ARG_NONE = 0,
    ARG_STRING,
    ARG_NUMBER,
    ARG_INTEGER,
    ARG_LINE,
    ARG_COLUMN,
    ARG_ERROR_CODE
} Arg_Type;

typedef struct Argument {
    Arg_Type type;
    union {
        struct {
            char* ptr;
            size_t len;
        } str;
        long int integer;
        double number;
        ELTN_Error errcode;
    } u;
} Argument;

typedef struct Event_Record {
    struct Event_Record* next;
    ELTN_Event event;
    int argc;
    Argument* argv;
} Event_Record;


static Event_Record* Event_Record_new(ELTN_Parser* parser) {
    Event_Record* result = (Event_Record*)malloc(sizeof(Event_Record));
    char *strval;
    size_t strlen;

    memset(result, 0, sizeof(Event_Record));
    result->next = NULL;
    result->event = ELTN_Parser_event(parser);
    switch (result->event) {
        case ELTN_STREAM_START:
        case ELTN_STREAM_END:
        case ELTN_TABLE_START:
        case ELTN_TABLE_END:
        case ELTN_VALUE_TRUE:
        case ELTN_VALUE_FALSE:
        case ELTN_VALUE_NIL:
            result->argc = 0;
            break;
        case ELTN_COMMENT:
        case ELTN_DEF_NAME:
        case ELTN_KEY_STRING:
        case ELTN_VALUE_STRING:
            result->argc = 1;
            result->argv = malloc(sizeof(Argument) * result->argc);
            result->argv[0].type = ARG_STRING;
            ELTN_Parser_string(parser, &strval, &strlen);
            result->argv[0].u.str.ptr = strval;
            result->argv[0].u.str.len = strlen;
            break;
        case ELTN_KEY_NUMBER:
        case ELTN_VALUE_NUMBER:
            result->argc = 1;
            result->argv = malloc(sizeof(Argument) * result->argc);
            result->argv[0].type = ARG_NUMBER;
            result->argv[0].u.number = ELTN_Parser_number(parser);
            break;
        case ELTN_KEY_INTEGER:
        case ELTN_VALUE_INTEGER:
            result->argc = 1;
            result->argv = malloc(sizeof(Argument) * result->argc);
            result->argv[0].type = ARG_INTEGER;
            result->argv[0].u.integer = ELTN_Parser_integer(parser);
            break;
        case ELTN_ERROR:
            result->argc = 3;
            result->argv = malloc(sizeof(Argument) * result->argc);
            result->argv[0].type = ARG_LINE;
            result->argv[0].u.integer = ELTN_Parser_error_line(parser);
            result->argv[1].type = ARG_COLUMN;
            result->argv[1].u.integer = ELTN_Parser_error_column(parser);
            result->argv[2].type = ARG_ERROR_CODE;
            result->argv[2].u.errcode = ELTN_Parser_error_code(parser);
            break;
    }

    return result;
}

static void Event_Record_free(Event_Record *ev) {
    for (int i = 0; i < ev->argc; i++) {
        if (ev->argv[i].type == ARG_STRING && ev->argv[i].u.str.ptr != NULL) {
            free(ev->argv[i].u.str.ptr);
        }
    }
    free(ev->argv);
}

/****************************************************************************/

typedef struct String_Buffer {
    char* bytes;
    size_t size;
    size_t used;
} String_Buffer;

String_Buffer* String_Buffer_new() {
    String_Buffer* result = malloc(sizeof(String_Buffer));

    result->bytes = NULL;
    result->size = 0;
    result->used = 0;
    return result;
}

static bool make_room(String_Buffer* self, size_t incr) {
    if (self->bytes == NULL || self->used + incr >= self->size) {
        size_t newsize = self->size + MAX(incr, INIT_BUFFER_SIZE);
        char* result = (char *)realloc(self->bytes, newsize);

        if (result == NULL) {
            // Maybe an error message?
            return false;
        }
        self->bytes = result;
        self->size = newsize;
    }
    return true;
}

static void String_Buffer_append_char(String_Buffer* self, char c) {
    if (!make_room(self, 1)) {
        return;
    }
    self->bytes[self->used] = c;
    self->used++;
}

static void String_Buffer_append_string(String_Buffer* self, const char* text,
                                       size_t size) {
    if (!make_room(self, size)) {
        return;
    }
    memcpy(self->bytes + self->used, text, size);
    self->used += size;
}

static void String_Buffer_to_string(String_Buffer* self, char** outstr,
                                    size_t* outlen) {
    String_Buffer_append_char(self, '\0');
    (*outlen) = self->used - 1;
    (*outstr) = realloc(self->bytes, self->used);
    self->bytes = NULL;
    self->used = 0;
    self->size = 0;
}

static void String_Buffer_free(String_Buffer* self) {
    if (self->bytes != NULL) {
        free(self->bytes);
    }
    free(self);
}

/****************************************************************************/

static void append_hex_escape(String_Buffer* strbuf, int c) {
    char tmpbuf[8];
    size_t written;

    memset(tmpbuf, 0, sizeof(tmpbuf));
    written = snprintf(tmpbuf, sizeof(tmpbuf), "\\x%02x", (int)c);
    String_Buffer_append_string(strbuf, tmpbuf, written);
}

static void quote_string(const char* instr, const size_t inlen,
                          char** outstrptr, size_t* outlenptr) {
    String_Buffer* strbuf = String_Buffer_new();

    String_Buffer_append_char(strbuf, '"');
    for (size_t i = 0; i < inlen; i++) {
        char c = instr[i];

        switch (c) {
        case '\0':
            String_Buffer_append_string(strbuf, "\\0", 2);
            break;
        case '\"':
            String_Buffer_append_string(strbuf, "\\\"", 2);
            break;
        case '\'':
            String_Buffer_append_string(strbuf, "\\\'", 2);
            break;
        case '\a':
            String_Buffer_append_string(strbuf, "\\a", 2);
            break;
        case '\b':
            String_Buffer_append_string(strbuf, "\\b", 2);
            break;
        case '\f':
            String_Buffer_append_string(strbuf, "\\f", 2);
            break;
        case '\n':
            String_Buffer_append_string(strbuf, "\\n", 2);
            break;
        case '\r':
            String_Buffer_append_string(strbuf, "\\r", 2);
            break;
        case '\t':
            String_Buffer_append_string(strbuf, "\\t", 2);
            break;
        case '\v':
            String_Buffer_append_string(strbuf, "\\v", 2);
            break;
        default:
            if (isprint(c) || c < 0) {
                String_Buffer_append_char(strbuf, c);
            } else {
                append_hex_escape(strbuf, c);
                break;
            }
        }
    }
    String_Buffer_append_char(strbuf, '"');
    String_Buffer_to_string(strbuf, outstrptr, outlenptr);
    String_Buffer_free(strbuf);
}

static void build_json_from_events(FILE* outfile, Event_Record* reclist) {
    // TODO: do this for real
    fprintf(outfile, "[\n");
    for (Event_Record* ptr = reclist; ptr != NULL; ptr = ptr->next) {
        fprintf(outfile, "  [\"%s\"", ELTN_Event_name(ptr->event));
        for (int i = 0; i < ptr->argc; i++) {
            Argument* arg = &(ptr->argv[i]);
            char* outstr = NULL;
            size_t outlen = 0;

            switch (arg->type) {
            case ARG_STRING:
                quote_string(arg->u.str.ptr, arg->u.str.len, &outstr, &outlen);
                fprintf(outfile, ", %*s", (int)outlen, outstr);
                free(outstr);
                break;
            case ARG_NUMBER:
                fprintf(outfile, ", %g", arg->u.number);
                break;
            case ARG_INTEGER:
            case ARG_LINE:
            case ARG_COLUMN:
                fprintf(outfile, ", %ld", arg->u.integer);
                break;
            case ARG_ERROR_CODE:
                fprintf(outfile, ", \"%s\"", ELTN_Error_name(arg->u.errcode));
                break;
            default:
                // do nothing
                break;
            }
        }
        fprintf(outfile, "]");
        if (ptr->event != ELTN_STREAM_END) {
            fprintf(outfile, ",");
        }
        fprintf(outfile, "\n");
    }
    fprintf(outfile, "]\n");
}

/**
 * Run a single parser from stdin and translate it to JSON on stdout.
 */
int main(void) {
    int result = 0;
    Event_Record* evhead = NULL;
    Event_Record* evtail = NULL;

    /*
     * Create an ELTN_Parser to run the test
     */
    ELTN_Parser* parser = ELTN_Parser_new();

    /*
     * Run the test text through the test parser
     * and gather events as we go.
     */
    ELTN_Parser_read_file(parser, stdin);

    evhead = Event_Record_new(parser);
    evtail = evhead;

    while (ELTN_Parser_has_next(parser)) {
        Event_Record* newrec;

        ELTN_Parser_next(parser);
        newrec = Event_Record_new(parser);
        evtail->next = newrec;
        evtail = newrec;
    }

    if (evtail->event == ELTN_ERROR) {
        fprintf(stderr, "ERROR in line %ld, column %ld: %s\n",
                evtail->argv[0].u.integer, evtail->argv[1].u.integer,
                ELTN_Error_name(evtail->argv[3].u.errcode));
        result = -1;
    } else {
        build_json_from_events(stdout, evhead);
    }

    while (evhead != NULL) {
        Event_Record* oldptr = evhead;
        evhead = evhead->next;
        Event_Record_free(oldptr);
    }

    if (parser != NULL) {
        ELTN_Parser_free(parser);
        parser = NULL;
    }
    return result;
}
