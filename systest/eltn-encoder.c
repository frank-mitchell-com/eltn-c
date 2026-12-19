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
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include "eltn.h"
#include "cJSON.h"

#define INIT_BUFFER_SIZE    (1024)

#define ELTN_ERROR          1
#define OUT_OF_MEMORY       2
#define INCORRECT_JSON      3

#define ASSERT_JSON(predicate, message) \
    do { \
        if (!(predicate)) { \
            fprintf(stderr, (message)); \
            exit(INCORRECT_JSON); \
        } \
    } while (0);


static void walk_parse_tree(cJSON* json, ELTN_Emitter* emitter) {
    bool is_def_table = false;

    ASSERT_JSON(cJSON_IsObject(json), "Should be an Object");
    cJSON* type = cJSON_GetObjectItem(json, "type");

    ASSERT_JSON(type != NULL, "Should have a type");
    if (strcmp(cJSON_GetStringValue(type), "def-table") == 0) {
        is_def_table = true;
    } else if (strcmp(cJSON_GetStringValue(type), "table") == 0) {
        ELTN_Emitter_table_start(emitter);
    } else {
        ASSERT_JSON(false, "Should be some kind of table");
    }

    cJSON* array = cJSON_GetObjectItem(json, "value");

    ASSERT_JSON(cJSON_IsArray(array), "Should be an Array");
    int arraysize = cJSON_GetArraySize(array);

    for (int index = 0; index < arraysize; index++) {
        cJSON* pair = cJSON_GetArrayItem(array, index);

        ASSERT_JSON(cJSON_IsObject(pair), "Should be a Pair (Object)");

        cJSON* key = cJSON_GetObjectItem(pair, "key");

        if (key != NULL) {
            cJSON* keytype = cJSON_GetObjectItem(key, "type");
            char* typestring = cJSON_GetStringValue(keytype);
            cJSON* keyvalue = cJSON_GetObjectItem(key, "value");

            if (strcmp(typestring, "integer") == 0) {
                long int integer = (long int)cJSON_GetNumberValue(keyvalue);

                ELTN_Emitter_key_integer(emitter, integer);
            } else if (strcmp(typestring, "number") == 0) {
                double number = cJSON_GetNumberValue(keyvalue);

                ELTN_Emitter_key_number(emitter, number);
            } else {
                char* string = cJSON_GetStringValue(keyvalue);

                if (is_def_table) {
                    ELTN_Emitter_def_name(emitter, string, strlen(string));
                } else {
                    ELTN_Emitter_key_string(emitter, string, strlen(string));
                }
            }
        }

        cJSON* value = cJSON_GetObjectItem(pair, "value");

        ASSERT_JSON(value != NULL, "Should have a value");
        cJSON* valuetype = cJSON_GetObjectItem(value, "type");
        char* typename = cJSON_GetStringValue(valuetype);
        cJSON* valuevalue = cJSON_GetObjectItem(value, "value");

        if (strcmp(typename, "table") == 0) {
            walk_parse_tree(value, emitter);
        } else if (strcmp(typename, "nil") == 0) {
            ELTN_Emitter_value_nil(emitter);
        } else if (strcmp(typename, "boolean") == 0) {
            if (cJSON_IsTrue(valuevalue)) {
                ELTN_Emitter_value_boolean(emitter, true);
            } else if (cJSON_IsFalse(valuevalue)) {
                ELTN_Emitter_value_boolean(emitter, false);
            } else {
                ASSERT_JSON(false, "Booleans are only true or false");
            }
        } else if (strcmp(typename, "integer") == 0) {
            long int integer = (long int)cJSON_GetNumberValue(valuevalue);

            ELTN_Emitter_value_integer(emitter, integer);
        } else if (strcmp(typename, "number") == 0) {
            double number = cJSON_GetNumberValue(valuevalue);

            ELTN_Emitter_value_number(emitter, number);
        } else if (strcmp(typename, "string") == 0) {
            char* string = cJSON_GetStringValue(valuevalue);

            ELTN_Emitter_value_string(emitter, string, strlen(string));
        } else {
            ASSERT_JSON(false, "No other types in ELTN");
        }
    }

    if (!is_def_table) {
        ELTN_Emitter_table_end(emitter);
    }
}

int main(void) {
    /*
     * Read all of stdin into a giant string
     */
    size_t nread;
    ssize_t nwrite;
    size_t filesiz = 0;
    size_t filecap = 0;
    char* filestr = NULL;
    cJSON* json = NULL;
    ELTN_Emitter* emitter = NULL;
    char tmpbuffer[1024];

    memset(tmpbuffer, 0, sizeof(tmpbuffer));

    /*
     * Read all the contents of stdin
     */
    do {
        nread = fread(tmpbuffer, 1, sizeof(tmpbuffer) - 1, stdin);
        if (filesiz + nread + 1 >= filecap) {
            char* newstr = realloc(filestr, filecap + INIT_BUFFER_SIZE);

            if (newstr == NULL) {
                fprintf(stderr, "Cannot allocate more memory; exiting...");
                exit(OUT_OF_MEMORY);
            }
            filestr = newstr;
            filecap += INIT_BUFFER_SIZE;
        }
        strncpy(filestr + filesiz, tmpbuffer, nread);
        filesiz += nread;
    } while (nread > 0 && !feof(stdin));

    filestr[filesiz] = '\0';

    /*
     * Parse JSON from the giant string (via cJSON?)
     */
    json = cJSON_ParseWithLength(filestr, filesiz);

    if (json == NULL) {
        fprintf(stderr, "ERROR: Can't create a JSON tree; exiting.\n");
        exit(INCORRECT_JSON);
    }

    /*
     * Walk the parse tree with an ELTN_Emitter
     */
    emitter = ELTN_Emitter_new();

    if (emitter == NULL) {
        fprintf(stderr, "ERROR: Can't allocate an emitter; exiting.\n");
        exit(OUT_OF_MEMORY);
    }

    walk_parse_tree(json, emitter);

    if (ELTN_Emitter_error_code(emitter) != ELTN_OK) {
        char* str = NULL;
        size_t len = 0;

        ELTN_Emitter_error_path(emitter, &str, &len);
        fprintf(stderr, "ERROR: %s before path \"%s\"\n",
                ELTN_Error_name(ELTN_Emitter_error_code(emitter)), str);
        free(str);
        exit(ELTN_ERROR);
    }

    /*
     * Write the text to stdout
     */
    nwrite = ELTN_Emitter_write_file(emitter, stdout);
    if (nwrite < 0) {
        fprintf(stderr, "ERROR: Cannot write ELTN. Error Code: %s\n",
                ELTN_Error_name(ELTN_Emitter_error_code(emitter)));
        exit(ELTN_ERROR);
    }

    free(filestr);
    filestr = NULL;
    filesiz = 0;
    filecap = 0;

    if (json != NULL) {
        cJSON_Delete(json);
    }

    if (emitter != NULL) {
        ELTN_Emitter_free(emitter);
    }

    return 0;
}
