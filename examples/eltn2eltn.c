/*
 * Copyright 2025 Frank Mitchell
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
#include <errno.h>
#include "eltn.h"

/*
 * Main function.
 */
int main(int argc, char** argv) {
    int result = 0;
    ELTN_Parser* parse = NULL;
    ELTN_Emitter* emit = NULL;
    char* infilename = NULL;
    char* outfilename = NULL;
    FILE* ifp = NULL;
    FILE* ofp = NULL;
    ssize_t readresult, writeresult;

    /*
     * Parse args
     */
    if (argc != 3) {
        printf("Usage: %s ELTN-INPUT ELTN-OUTPUT\n", argv[0]);
        result = -1;
        goto finally;
    }

    infilename = argv[1];
    outfilename = argv[2];

    /*
     * Read in ELTN
     */
    ifp = fopen(infilename, "r");
    if (ifp == NULL) {
        result = errno;
        fprintf(stderr,
                "%s: fopen(\"%s\", \"r\") failed: errno = %d; exiting.\n",
                argv[0], infilename, result);
        goto finally;
    }

    parse = ELTN_Parser_new();
    if (parse == NULL) {
        result = errno;
        printf("%s: ELTN_Parser_new() failed: errno = %d; exiting.\n",
               argv[0], result);
        goto finally;
    }

    ELTN_Parser_set_include_comments(parse, true);

    readresult = ELTN_Parser_read_file(parse, ifp);

    if (readresult < 0) {
        result = errno;
        fprintf(stderr,
                "%s: ELTN_Parser_read_file() failed: errno = %d; exiting.\n",
                argv[0], result);
        goto finally;
    }

    /*
     * Create ELTN equivalent
     */
    emit = ELTN_Emitter_new();
    if (emit == NULL) {
        result = errno;
        fprintf(stderr, "%s: ELTN_Emitter_new() failed: errno = %d; exiting.\n",
                argv[0], result);
        goto finally;
    }

    /*
     * Echo events from the parse to the emitter
     */
    while (ELTN_Parser_has_next(parse)) {
        ELTN_Event event;
        char* string = NULL;
        size_t strlen = 0;
        const char* evstr;
        const char* errstr;
        unsigned int errline, errcol;

        ELTN_Parser_next(parse);
        event = ELTN_Parser_event(parse);
        evstr = ELTN_Event_name(event);

        ELTN_Parser_string(parse, &string, &strlen);

        switch (event) {
        case ELTN_ERROR:
            errstr = ELTN_Error_name(ELTN_Parser_error_code(parse));
            errline = ELTN_Parser_error_line(parse);
            errcol = ELTN_Parser_error_column(parse);
            fprintf(stderr, "%s %s (%u:%u) <<%*s>>; ABORTING ELTN Emit phase\n",
                    evstr, errstr, errline, errcol, (int)strlen, string);
            ELTN_Parser_free_string(parse, string);
            goto finally;
        case ELTN_STREAM_START:
        case ELTN_STREAM_END:
            /*
               do nothing 
             */
            break;
        case ELTN_COMMENT:
            ELTN_Emitter_comment(emit, string, strlen);
            break;
        case ELTN_DEF_NAME:
            ELTN_Emitter_def_name(emit, string, strlen);
            break;
        case ELTN_KEY_STRING:
            ELTN_Emitter_key_string(emit, string, strlen);
            break;
        case ELTN_KEY_NUMBER:
            ELTN_Emitter_key_number(emit, ELTN_Parser_number(parse));
            break;
        case ELTN_KEY_INTEGER:
            ELTN_Emitter_key_integer(emit, ELTN_Parser_integer(parse));
            break;
        case ELTN_VALUE_STRING:
            ELTN_Emitter_value_string(emit, string, strlen);
            break;
        case ELTN_VALUE_NUMBER:
            ELTN_Emitter_value_number(emit, ELTN_Parser_number(parse));
            break;
        case ELTN_VALUE_INTEGER:
            ELTN_Emitter_value_integer(emit, ELTN_Parser_integer(parse));
            break;
        case ELTN_VALUE_TRUE:
            ELTN_Emitter_value_boolean(emit, true);
            break;
        case ELTN_VALUE_FALSE:
            ELTN_Emitter_value_boolean(emit, false);
            break;
        case ELTN_VALUE_NIL:
            ELTN_Emitter_value_nil(emit);
            break;
        case ELTN_TABLE_START:
            ELTN_Emitter_table_start(emit);
            break;
        case ELTN_TABLE_END:
            ELTN_Emitter_table_end(emit);
            break;
        default:
            fprintf(stderr, "UNKNOWN EVENT: %s <<%*s>>; ABORTING Emit phase\n",
                    evstr, (int)strlen, string);
            ELTN_Parser_free_string(parse, string);
            goto finally;
        }
        ELTN_Parser_free_string(parse, string);
        string = NULL;
        strlen = 0;

        if (ELTN_Emitter_error_code(emit) != ELTN_OK) {
            char* pathstr = NULL;
            size_t pathlen = 0;

            errstr = ELTN_Error_name(ELTN_Emitter_error_code(emit));
            ELTN_Emitter_error_path(emit, &pathstr, &pathlen);

            fprintf(stderr, "%s %s (%*s); ABORTING ELTN Emit phase\n",
                    evstr, errstr, (int)pathlen, pathstr);
            ELTN_Emitter_free_string(emit, pathstr);
            goto finally;
        }
    }

    /*
     * Emit ELTN
     */
    ofp = fopen(outfilename, "w");
    if (ofp == NULL) {
        result = errno;
        fprintf(stderr,
                "%s: fopen(\"%s\", \"w\") failed: errno = %d; exiting.\n",
                argv[0], outfilename, result);
        goto finally;
    }

    writeresult = ELTN_Emitter_write_file(emit, ofp);

    if (writeresult < 0) {
        result = errno;
        fprintf(stderr,
                "%s: ELTN_Emitter_write_file() failed: errno = %d; exiting.\n",
                argv[0], result);
        goto finally;
    }

    fflush(ofp);

  finally:
    /*
     * Clean up
     */
    if (ifp != NULL) {
        fclose(ifp);
    }
    if (ofp != NULL) {
        fclose(ofp);
    }
    if (parse != NULL) {
        ELTN_Parser_free(parse);
    }
    if (emit != NULL) {
        ELTN_Emitter_free(emit);
    }
    return result;
}
