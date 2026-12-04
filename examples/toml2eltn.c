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
#include <string.h>
#include <errno.h>
#include "tomlc17.h"
#include "eltn.h"


static void format_date_time(toml_datum_t* topptr, ELTN_Emitter* eltn) {
    size_t buflen;
    char tmpbuf[128];

    memset(tmpbuf, 0, sizeof(tmpbuf));
    switch (topptr->type) {
    case TOML_DATE:
        buflen = sprintf(tmpbuf, "%04d-%02d-%02d", (int)topptr->u.ts.year,
                         (int)topptr->u.ts.month, (int)topptr->u.ts.day);
        break;
    case TOML_TIME:
        buflen = sprintf(tmpbuf, "%02d:%02d:%02d.%06d", (int)topptr->u.ts.hour,
                         (int)topptr->u.ts.minute, (int)topptr->u.ts.second,
                         (int)topptr->u.ts.usec);
        break;
    case TOML_DATETIME:
        buflen = sprintf(tmpbuf, "%04d-%02d-%02dT%02d:%02d:%02d.%06d",
                         (int)topptr->u.ts.year,
                         (int)topptr->u.ts.month,
                         (int)topptr->u.ts.day,
                         (int)topptr->u.ts.hour,
                         (int)topptr->u.ts.minute,
                         (int)topptr->u.ts.second,
                         (int)topptr->u.ts.usec);
        break;
    case TOML_DATETIMETZ:
        buflen = sprintf(tmpbuf, "%04d-%02d-%02dT%02d:%02d:%02d.%06d%+03d:%02d",
                         (int)topptr->u.ts.year,
                         (int)topptr->u.ts.month,
                         (int)topptr->u.ts.day,
                         (int)topptr->u.ts.hour,
                         (int)topptr->u.ts.minute,
                         (int)topptr->u.ts.second,
                         (int)topptr->u.ts.usec,
                         (int)topptr->u.ts.tz / 60,
                         (int)topptr->u.ts.tz % 60);
        break;
    default:
        /* Shouldn't reach here */
        break;
    }
    ELTN_Emitter_value_string(eltn, tmpbuf, buflen);
}

static void walk_parse_tree(toml_datum_t* topptr, ELTN_Emitter* eltn) {
    switch (topptr->type) {
        case TOML_STRING:
            if (topptr->u.str.len > 0) {
                ELTN_Emitter_value_string(eltn, topptr->u.str.ptr,
                                          (size_t)topptr->u.str.len);
            } else {
                size_t len = strlen(topptr->u.s);

                ELTN_Emitter_value_string(eltn, topptr->u.str.ptr, len);
            }
            break;
        case TOML_INT64:
            ELTN_Emitter_value_integer(eltn, (long int)topptr->u.int64);
            break;
        case TOML_FP64:
            ELTN_Emitter_value_number(eltn, (long int)topptr->u.fp64);
            break;
        case TOML_BOOLEAN:
            ELTN_Emitter_value_boolean(eltn, topptr->u.boolean);
            break;
        case TOML_DATE:
        case TOML_TIME:
        case TOML_DATETIME:
        case TOML_DATETIMETZ:
            format_date_time(topptr, eltn);
            break;
        case TOML_ARRAY:
            ELTN_Emitter_table_start(eltn);
            for (int32_t i = 0; i < topptr->u.arr.size; i++) {
                toml_datum_t* value = &(topptr->u.arr.elem[i]);
                walk_parse_tree(value, eltn);
            }
            ELTN_Emitter_table_end(eltn);
            break;
        case TOML_TABLE:
            ELTN_Emitter_table_start(eltn);
            for (int32_t i = 0; i < topptr->u.tab.size; i++) {
                const char* key = topptr->u.tab.key[i];
                int keylen = topptr->u.tab.len[i];
                toml_datum_t* value = &(topptr->u.tab.value[i]);

                ELTN_Emitter_key_string(eltn, key, keylen);
                walk_parse_tree(value, eltn);
            }
            ELTN_Emitter_table_end(eltn);
            break;
        default:
            fprintf(stderr, "Can't interpret value type %d; skipping.",
                    topptr->type);
            break;
    }
}

/*
 * Main function.
 */
int main(int argc, char** argv) {
    int result = 0;
    ELTN_Emitter* eltn = NULL;
    toml_result_t toml;
    char* infilename = NULL;
    char* outfilename = NULL;
    FILE* infile = NULL;
    FILE* outfile = NULL;
    ssize_t writeresult = 0;

    /*
     * Parse args
     */
    if (argc != 3) {
        fprintf(stderr, "USAGE: %s JSONINPUT ELTNOUTPUT\n", argv[0]);
        result = -1;
        goto finally;
    }

    infilename = argv[1];
    outfilename = argv[2];

    /* TODO */

    /*
     * Read in TOML
     */
    infile = fopen(infilename, "r");
    if (infile == NULL) {
        result = errno;
        fprintf(stderr, "%s: fopen(): errno = %d; exiting.\n", argv[0], result);
        goto finally;
    }

    toml = toml_parse_file(infile);

    fclose(infile);
    infile = NULL;

    /* check for TOML errors */
    if (!toml.ok) {
        fprintf(stderr, "%s: TOML Error: \"%s\"; exiting.\n",
                argv[0], toml.errmsg);
        goto finally;
    }

    /*
     * Create ELTN equivalent
     */
    eltn = ELTN_Emitter_new();
    if (eltn == NULL) {
        result = errno;
        fprintf(stderr, "%s: ELTN_Emitter_new() failed: errno = %d; exiting.\n",
                argv[0], result);
        goto finally;
    }

    /* recurse TOML structure */
    walk_parse_tree(&(toml.toptab), eltn);

    /*
     * Emit ELTN
     */
    outfile = fopen(outfilename, "w");
    if (outfile == NULL) {
        result = errno;
        fprintf(stderr, "%s: fopen(): errno = %d; exiting.\n", argv[0], result);
        goto finally;
    }

    writeresult = ELTN_Emitter_write_file(eltn, outfile);

    if (writeresult < 0) {
        result = errno;
        fprintf(stderr, "%s: ELTN_Emitter_write_file() failed: errno = %d; exiting.\n",
                argv[0], result);
        goto finally;
    }

    /*
     * Clean up
     */
finally:
    if (infile != NULL) {
        fclose(infile);
    }
    if (outfile != NULL) {
        fflush(outfile);
        fclose(outfile);
    }
    if (eltn != NULL) {
        ELTN_Emitter_free(eltn);
    }
    toml_free(toml);

    return result;
}
