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
#include <stdio.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>
#include "eltn.h"

#define INIT_BUFFER_SIZE   256

#define MAX(a, b)   (((a) > (b)) ? (a) : (b))

/**
 * @file
 *
 * The ELTN Decoder, which turns ELTN into a JSON parse tree.
 */

/**
 * A record of an ELTN Event, complete with arguments.
 */
typedef struct Event_Record {
    struct Event_Record* next;
    ELTN_Event event;
    union {
        struct {                // ELTN_KEY_STRING, ELTN_VALUE_STRING, ELTN_DEF_NAME,
            char* ptr;          // ELTN_COMMENT
            size_t len;
        } str;
        long int integer;       // ELTN_KEY_INTEGER, ELTN_VALUE_INTEGER
        double number;          // ELTN_KEY_NUMBER, ELTN_VALUE_NUMBER
        struct {                // ELTN_ERROR
            unsigned int line;
            unsigned int column;
            ELTN_Error errcode;
        } error;
    } u;
} Event_Record;

/**
 * Create a new Event_Record from the current state of a parser
 *
 * @param parser    The ELTN parser
 * @result an Event_Record capturing the Parser's current state.
 */
static Event_Record* Event_Record_new(ELTN_Parser* parser) {
    Event_Record* result = (Event_Record *) malloc(sizeof(Event_Record));
    char* string_value;
    size_t string_length;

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
        // no argument
        break;
    case ELTN_COMMENT:
    case ELTN_DEF_NAME:
    case ELTN_KEY_STRING:
    case ELTN_VALUE_STRING:
        ELTN_Parser_string(parser, &string_value, &string_length);
        result->u.str.ptr = string_value;
        result->u.str.len = string_length;
        break;
    case ELTN_KEY_NUMBER:
    case ELTN_VALUE_NUMBER:
        result->u.number = ELTN_Parser_number(parser);
        break;
    case ELTN_KEY_INTEGER:
    case ELTN_VALUE_INTEGER:
        result->u.integer = ELTN_Parser_integer(parser);
        break;
    case ELTN_ERROR:
        result->u.error.line = ELTN_Parser_error_line(parser);
        result->u.error.column = ELTN_Parser_error_column(parser);
        result->u.error.errcode = ELTN_Parser_error_code(parser);
        break;
    }

    return result;
}

/**
 * Free an Event_Record, including its sub-objects.
 *
 * @param ev an Event_Record
 */
static void Event_Record_free(Event_Record* ev) {
    switch (ev->event) {
    case ELTN_COMMENT:
    case ELTN_DEF_NAME:
    case ELTN_KEY_STRING:
    case ELTN_VALUE_STRING:
        if (ev->u.str.ptr != NULL) {
            free(ev->u.str.ptr);
        }
        break;
    default:
        // do nothing
        break;
    }
    free(ev);
}

/****************************************************************************/

/**
 * A convenience object to append to a C string then reap it at the end.
 */
typedef struct String_Buffer {
    char* bytes;
    size_t size;
    size_t used;
} String_Buffer;

static String_Buffer* String_Buffer_new() {
    String_Buffer* result = malloc(sizeof(String_Buffer));

    result->bytes = NULL;
    result->size = 0;
    result->used = 0;
    return result;
}

/**
 * A function to increase the maximum length of a String_Buffer
 *
 * @param self The String_Buffer
 * @param incr The amount by which to extend capacity
 */
static void make_room(String_Buffer* self, size_t incr) {
    if (self->bytes == NULL || self->used + incr >= self->size) {
        size_t newsize = self->size + MAX(incr, INIT_BUFFER_SIZE);
        char* result = (char *)realloc(self->bytes, newsize);

        if (result == NULL) {
            fprintf(stderr, "Cannot allocate more memory; exiting ...");
            exit(EXIT_FAILURE);
        }
        self->bytes = result;
        self->size = newsize;
    }
}

/**
 * Append a character to the String_Buffer's internal char array.
 *
 * @param self The String_Buffer
 * @param c The character to append
 */
static void String_Buffer_append_char(String_Buffer* self, char c) {
    make_room(self, 1);
    self->bytes[self->used] = c;
    self->used++;
}

/**
 * Append a string to the String_Buffer's internal char array.
 * The caller must provide the string's length, in case it is only part
 * of a longer string or not null-terminated.
 *
 * @param self The String_Buffer
 * @param text The string to append
 * @param size The length of @p text
 */
static void String_Buffer_append_string(String_Buffer* self, const char* text,
                                        size_t size) {
    make_room(self, size);
    memcpy(self->bytes + self->used, text, size);
    self->used += size;
}

/**
 * Surrender the String_Buffer's char array as a new string.
 *
 * @param self The String Buffer
 * @param outstr A pointer to the variable that will receive the string
 * @param outlen A pointer to the variable that will receive the string's
 *               length
 */
static void String_Buffer_to_string(String_Buffer* self, char** outstr,
                                    size_t* outlen) {
    String_Buffer_append_char(self, '\0');
    (*outlen) = self->used - 1;
    (*outstr) = realloc(self->bytes, self->used);
    self->bytes = NULL;
    self->used = 0;
    self->size = 0;
}

/**
 * Free the String_Buffer's memory back to the heap.
 *
 * @param self The String_Buffer
 */
static void String_Buffer_free(String_Buffer* self) {
    if (self->bytes != NULL) {
        free(self->bytes);
    }
    free(self);
}

/****************************************************************************/

/**
 * Append a JSON-style Unicode escape.
 *
 * @param strbuf  A String_Buffer containing the JSON string
 * @param c a Unicode code point no more than 0xFFFF.
 */
static void append_unicode_escape(String_Buffer* strbuf, int c) {
    char tmpbuf[12];
    size_t written;

    memset(tmpbuf, 0, sizeof(tmpbuf));
    written = snprintf(tmpbuf, sizeof(tmpbuf), "\\u%04x", (int)c);
    String_Buffer_append_string(strbuf, tmpbuf, written);
}

/**
 * Create a copy of a string with all special characters escaped according to
 * JSON standards.
 *
 * @param instr The source string
 * @param inlen The source string's length
 * @param outstrptr A pointer to the variable which will receive the new string
 * @param outlenptr A pointer to the variable with the new string's length
 */
static void quote_string(const char* instr, const size_t inlen,
                         char** outstrptr, size_t* outlenptr) {
    String_Buffer* strbuf = String_Buffer_new();

    String_Buffer_append_char(strbuf, '"');
    for (size_t i = 0; i < inlen; i++) {
        char c = instr[i];

        switch (c) {
        case '\"':
            String_Buffer_append_string(strbuf, "\\\"", 2);
            break;
        case '\\':
            String_Buffer_append_string(strbuf, "\\\\", 2);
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
        default:
            if (isprint(c) || c < 0) {
                String_Buffer_append_char(strbuf, c);
            } else {
                append_unicode_escape(strbuf, c);
                break;
            }
        }
    }
    String_Buffer_append_char(strbuf, '"');
    String_Buffer_to_string(strbuf, outstrptr, outlenptr);
    String_Buffer_free(strbuf);
}

/**
 * Append a Cell for a JSON parse tree of an ELTN event to a file.
 *
 * @param outfile   The file to write to
 * @param rec       An Event_Record recording the event
 */
static void build_event_value(FILE* outfile, const Event_Record* rec) {
    char* out_string = NULL;
    size_t out_length = 0;

    switch (rec->event) {
    case ELTN_COMMENT:
    case ELTN_DEF_NAME:
    case ELTN_KEY_STRING:
    case ELTN_VALUE_STRING:
        quote_string(rec->u.str.ptr, rec->u.str.len, &out_string, &out_length);
        fprintf(outfile, "{\"type\": \"string\", \"value\": %*s}",
                (int)out_length, out_string);
        free(out_string);
        break;
    case ELTN_KEY_NUMBER:
    case ELTN_VALUE_NUMBER:
        fprintf(outfile, "{\"type\": \"number\", \"value\": %g}",
                rec->u.number);
        break;
    case ELTN_KEY_INTEGER:
    case ELTN_VALUE_INTEGER:
        fprintf(outfile, "{\"type\": \"integer\", \"value\": %ld}",
                rec->u.integer);
        break;
    default:
        // do nothing
        break;
    }
}

/**
 * Does this record reflect the last in a sequence?
 *
 * @param rec  part of a chain of records of an ELTN parsing sequence
 */
static bool is_last_in_sequence(const Event_Record* rec) {
    if (rec->next == NULL) {
        return true;
    }
    switch (rec->next->event) {
    case ELTN_TABLE_END:
    case ELTN_STREAM_END:
        return true;
    default:
        return false;
    }
}

/**
 * Build the text of a JSON parse tree from a stream of events.
 * The JSON schema is described more fully in {@url ./doc/testrunner.md}.
 *
 * @param outfile   The file to write to
 * @param reclist   A list of Event_Records reflecting the parsing of an ELTN
 *                  file
 */
static void build_json_from_events(FILE* outfile, Event_Record* reclist) {
    bool in_def_table = false;
    bool in_table = false;
    bool in_pair = false;

    if (reclist->next->event == ELTN_DEF_NAME) {
        fprintf(outfile, "{\"type\":\"def-table\", \"value\": [");
        in_def_table = true;
        in_table = true;
    }
    for (Event_Record * rec = reclist; rec != NULL; rec = rec->next) {
        switch (rec->event) {
        case ELTN_DEF_NAME:
        case ELTN_KEY_STRING:
        case ELTN_KEY_NUMBER:
        case ELTN_KEY_INTEGER:
            fprintf(outfile, "{\"key\": ");
            build_event_value(outfile, rec);
            in_pair = true;
            break;
        case ELTN_VALUE_STRING:
        case ELTN_VALUE_NUMBER:
        case ELTN_VALUE_INTEGER:
            if (!in_pair) {
                fprintf(outfile, "{");
            }
            fprintf(outfile, "\"value\": ");
            build_event_value(outfile, rec);
            fprintf(outfile, "}");
            in_pair = false;
            break;
        case ELTN_VALUE_TRUE:
            if (!in_pair) {
                fprintf(outfile, "{");
            }
            fprintf(outfile,
                    "\"value\": {\"type\": \"boolean\", \"value\": true}}");
            in_pair = false;
            break;
        case ELTN_VALUE_FALSE:
            if (!in_pair) {
                fprintf(outfile, "{");
            }
            fprintf(outfile,
                    "\"value\": {\"type\": \"boolean\", \"value\": false}}");
            in_pair = false;
            break;
        case ELTN_VALUE_NIL:
            if (!in_pair) {
                fprintf(outfile, "{");
            }
            fprintf(outfile,
                    "\"value\": {\"type\": \"nil\", \"value\": null}}");
            in_pair = false;
            break;
        case ELTN_TABLE_START:
            if (!in_pair) {
                fprintf(outfile, "{");
            }
            fprintf(outfile, "\"value\": {\"type\": \"table\", \"value\": [");
            in_pair = false;
            in_table = true;
            break;
        case ELTN_TABLE_END:
            fprintf(outfile, "]}}");
            in_pair = false;
            break;
        default:
            // skip
            break;
        }
        if (!is_last_in_sequence(rec) && !in_table) {
            fprintf(outfile, ",");
        }
        in_table = false;
        fprintf(outfile, "\n");
    }
    if (in_def_table) {
        fprintf(outfile, "]}\n");
    }
}

/**
 * Run a single parser from stdin and translate it to JSON on stdout.
 */
int main(void) {
    int result = EXIT_SUCCESS;
    Event_Record* evhead;
    Event_Record* evtail;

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
        fprintf(stderr, "ERROR in line %u, column %u: %s\n",
                evtail->u.error.line, evtail->u.error.column,
                ELTN_Error_name(evtail->u.error.errcode));
        result = EXIT_FAILURE;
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
