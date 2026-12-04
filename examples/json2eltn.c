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
#include "cJSON.h"
#include "eltn.h"

#define INIT_BUFFER_SIZE   1024


static void walk_parse_tree(cJSON* json, ELTN_Emitter* eltn) {
    for (cJSON* element = json; element != NULL; element = element->next) {
        if (element->string != NULL) {
            char* keyval = element->string;
            size_t keylen = strlen(element->string);

            ELTN_Emitter_key_string(eltn, keyval, keylen);
        }

        if (cJSON_IsArray(element) || cJSON_IsObject(element)) {
            ELTN_Emitter_table_start(eltn);

            walk_parse_tree(element->child, eltn);

            ELTN_Emitter_table_end(eltn);
        } else if (cJSON_IsNumber(element)) {
            ELTN_Emitter_value_number(eltn, cJSON_GetNumberValue(element));
        } else if (cJSON_IsString(element)) {
            char* valstr = cJSON_GetStringValue(element);
            size_t vallen = strlen(valstr);

            ELTN_Emitter_value_string(eltn, valstr, vallen);
        } else if (cJSON_IsTrue(element)) {
            ELTN_Emitter_value_boolean(eltn, true);
        } else if (cJSON_IsFalse(element)) {
            ELTN_Emitter_value_boolean(eltn, false);
        } else if (cJSON_IsNull(element)) {
            ELTN_Emitter_value_nil(eltn);
        } else {
            fprintf(stderr, "Cannot translate element of type %d; skipping.",
                    element->type);
        }
    }
}

static void read_file(FILE* infile, char** bufptr, size_t* lenptr) {
    size_t total_read = 0;
    size_t total_buffer = INIT_BUFFER_SIZE;
    char* outbuffer = (char*)malloc(total_buffer);
    char* nextchar = outbuffer;

    while (!feof(infile) && !ferror(infile)) {
        size_t readlen
            = fread(nextchar, sizeof(char), INIT_BUFFER_SIZE, infile);

        total_read += readlen;
        if (total_read >= total_buffer) {
            outbuffer = realloc(outbuffer, total_buffer + INIT_BUFFER_SIZE);
            if (outbuffer == NULL) {
                break;
            }
            total_buffer += INIT_BUFFER_SIZE;
        }
        nextchar = outbuffer + total_read;
    }

    (*lenptr) = total_read;
    (*bufptr) = outbuffer;
}

/*
 * Main function.
 */
int main(int argc, char** argv) {
    int result = 0;
    char* infilename = NULL;
    char* outfilename = NULL;
    FILE* infile = NULL;
    FILE* outfile = NULL;
    cJSON* json = NULL;
    ELTN_Emitter* eltn = NULL;
    char* inbuffer = NULL;
    size_t inlength = 0;
    ssize_t outresult = 0;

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

    /*
     * Read in JSON
     */
    infile = fopen(infilename, "r");
    if (infile == NULL) {
        result = errno;
        fprintf(stderr, "%s: cannot open %s for reading; exiting.\n",
                argv[0], infilename);
        goto finally;
    }

    read_file(infile, &inbuffer, &inlength);
    if (inbuffer == NULL) {
        result = errno;
        fprintf(stderr, "%s: cannot read %s; exiting.\n",
                argv[0], infilename);
        goto finally;
    }

    json = cJSON_ParseWithLength(inbuffer, inlength);
    if (json == NULL) {
        result = errno;
        fprintf(stderr, "%s: cannot parse %s as JSON; exiting.\n",
                argv[0], infilename);
        goto finally;
    }

    free(inbuffer);
    inbuffer = NULL;

    /*
     * Create ELTN equivalent
     */
    eltn = ELTN_Emitter_new();
    if (eltn == NULL) {
        result = errno;
        fprintf(stderr, "%s: cannot create an ELTN_Emitter; exiting.\n",
                argv[0]);
        goto finally;
    }

    walk_parse_tree(json, eltn);

    /*
     * Emit ELTN
     */
    outfile = fopen(outfilename, "w");
    if (infile == NULL) {
        result = errno;
        fprintf(stderr, "%s: cannot open %s for writing; exiting.\n",
                argv[0], outfilename);
        goto finally;
    }

    outresult = ELTN_Emitter_write_file(eltn, outfile);
    if (outresult < 0) {
        result = errno;
        fprintf(stderr, "%s: cannot write ELTN to %s; exiting.\n",
                argv[0], outfilename);
        goto finally;
    }

finally:
    /*
     * Clean up
     */
    if (outfile != NULL) {
        fflush(outfile);
        fclose(outfile);
    }
    if (eltn != NULL) {
        ELTN_Emitter_free(eltn);
    }
    if (json != NULL) {
        cJSON_Delete(json);
    }
    if (inbuffer != NULL) {
        free(inbuffer);
    }
    if (infile != NULL) {
        fclose(infile);
    }
    return result;
}
