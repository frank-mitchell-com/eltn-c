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
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>
#include "eltn.h"

#define JSMN_STATIC         1
#define JSMN_STRICT         1
#include "jsmn.h"

/**
 * @file
 *
 * A version of the ELTN Encoder that uses the minimalist `jzmn` JSON parser
 * to convert JSON in a particular schema into ELTN.
 */

/**
 * The default buffer size for reading the document string.
 */
#define INIT_BUFFER_SIZE    (1024)

/**
 * Reallocate memory, or exit the program trying.
 *
 * @param oldptr pointer to the old memory
 * @param newsize the new, desired size of memory
 *
 * @return a pointer to the new memory, *never* NULL unless newsize == 0
 */
static void* xrealloc(void* oldptr, size_t newsize) {
    void* p;

    /*
     * should be C-17 behavior anyway, but just in case
     */
    if (newsize == 0) {
        free(oldptr);
        return NULL;
    }

    /*
     * Attempt to reallocate the old-fashioned way.
     */
    p = realloc(oldptr, newsize);

    if (p == NULL) {
        fprintf(stderr, "Cannot allocate more memory (errno=%d); exiting...\n",
                errno);
        free(oldptr);
        exit(EXIT_FAILURE);
    }
    return p;
}

/*---------------------------- JSMN PARSING ------------------------------*/

/**
 * Encapsulation of all data required for jasm.
 */
typedef struct {
    const char* filestr;
    size_t filesiz;
    jsmntok_t* currtok;
    size_t count;
} Parsing_State;

/**
 * Advance the parsing state by one token.
 *
 * @param state The jsmn parsing state
 */
static void next_token(Parsing_State* state) {
    if (state->count == 0) {
        fprintf(stderr, "Ran out of JSON tokens; exiting...\n");
        exit(EXIT_FAILURE);
    }
    state->count--;
    state->currtok = state->currtok + 1;
}

/**
 * Interpret the current token as a Number (C double)
 *
 * @param state The jsmn parsing state
 */
static double JSON_number(const Parsing_State* state) {
    return strtod(state->filestr + state->currtok->start, NULL);
}

/**
 * Interpret the current token as an integer Number (long int)
 *
 * @param state The jsmn parsing state
 */
static long int JSON_integer(const Parsing_State* state) {
    return strtol(state->filestr + state->currtok->start, NULL, 10);
}

/**
 * Interpret the current token as a boolean (bool)
 *
 * @param state The jsmn parsing state
 */
static bool JSON_boolean(const Parsing_State* state) {
    return state->filestr[state->currtok->start] != 'f';
}

/**
 * Whether the current token represents a JSON Object.
 *
 * @param state The jsmn parsing state
 */
static bool is_object(const Parsing_State* state) {
    return state->currtok->type == JSMN_OBJECT;
}

/**
 * Whether the current token represents a JSON Object.
 *
 * @param state The jsmn parsing state
 */
static bool is_array(const Parsing_State* state) {
    return state->currtok->type == JSMN_ARRAY;
}

/**
 * Whether the current token represents a JSON String with the specified
 * value.
 *
 * @param state The jsmn parsing state
 * @param expected The expected string value
 */
static bool is_string(const Parsing_State* state, const char* expected) {
    const jsmntok_t* token = state->currtok;
    const char* filestr = state->filestr;
    const char* teststr = filestr + token->start;
    const size_t testlen = token->end - token->start;

    return token->type == JSMN_STRING && strlen(expected) == testlen &&
        strncmp(expected, teststr, testlen) == 0;
}

/**
 * Assert a predicate about the JSON document.  Exits if false.
 *
 * @param predicate A boolean assertion about the JSON model
 * @param type (C string) The expected "type" of Object or Array.
 */
#define ASSERT_JSON(predicate, type)    \
    if (!(predicate)) { \
        fprintf(stderr, "Expected type %s at line %d; exiting...\n", \
                (type), __LINE__); \
        exit(EXIT_FAILURE); \
    }

/**
 * Assert that the current token is a JSON Object.
 *
 * @param state (Parsing_State*) The parsing state
 * @param type (C string) The expected "type" of Object or Array.
 */
#define ASSERT_OBJECT(state, type)  \
    ASSERT_JSON(is_object((state)), (type))

/**
 * Assert that the current token is a JSON Array.
 *
 * @param state (Parsing_State*) The parsing state
 * @param type (C string) The expected "type" of Object or Array.
 */
#define ASSERT_ARRAY(state, type)  \
    ASSERT_JSON(is_array((state)), (type))

/**
 * Assert that the current token is a JSON String with the given value
 *
 * @param state (Parsing_State*) The parsing state
 * @param value (C string literal) The expected string value of the JSON
 *        string.
 */
#define ASSERT_STRING(state, value)  \
    ASSERT_JSON(is_string((state), (value)), "String (\"" value "\")")

/*---------------------------- STRING PARSING ------------------------------*/

/**
 * Convert a UTF-16 character into one or more UTF-8 bytes.
 * Per the JSON spec, this code doesn't handle codepoints over U+FFFF.
 *
 * @param cp the Unicode codepoint, must be U+FFFF or less
 * @param outbuf a buffer to which to append the UTF-8
 * @param outsz the maximum number of characters that can be written
 */
static size_t write_utf8(uint32_t cp, unsigned char* outbuf, size_t outsz) {
    if (cp <= 0x7f) {
        outbuf[0] = (unsigned char)cp;
        return 1;
    } else if (cp <= 0x7ff && 2 < outsz) {
        outbuf[0] = (unsigned char)(0xC0 | (0x1F & (cp >> 6)));
        outbuf[1] = (unsigned char)(0x80 | (0x3F & cp));
        return 2;
    } else if (cp <= 0xffff && 3 < outsz) {
        outbuf[0] = (unsigned char)(0xE0 | (0x0F & (cp >> 12)));
        outbuf[1] = (unsigned char)(0x80 | (0x3F & (cp >> 6)));
        outbuf[2] = (unsigned char)(0x80 | (0x3F & cp));
        return 3;
    }
    return 0;
}

/**
 * Append a UTF-8 sequence to a string, as part of a "\u" escape.
 *
 * @param instr     the string being read, after the initial "\u"
 * @param buf       the output buffer
 * @param buflenptr a pointer to a variable with the buffer's length
 *
 * @return The number of characters appended: 4 if success, 0 if failure.
 */
static int append_unicode(const char* instr, char* buf, size_t* buflenptr) {
    char tmpbuf[5];
    uint32_t cp;
    size_t cplen;

    if (!(isxdigit(instr[0])) || !(isxdigit(instr[1])) ||
        !(isxdigit(instr[2])) || !(isxdigit(instr[3]))) {
        return 0;
    }
    tmpbuf[0] = instr[0];
    tmpbuf[1] = instr[1];
    tmpbuf[2] = instr[2];
    tmpbuf[3] = instr[3];
    tmpbuf[4] = '\0';
    cp = (uint32_t) (0xFFFF & strtol((const char *)tmpbuf, NULL, 16));

    cplen = write_utf8(cp, (unsigned char *)buf + (*buflenptr), *buflenptr);
    (*buflenptr) += cplen;
    return 4;
}


/**
 * Remove quotes from a JSON string and resolve escapes into the right bytes.
 *
 * @param state the current parsing state, which represents a string.
 * @param newstrptr new string with all escape sequences resolved;
 *         must be freed by free() to avoid memory leaks.
 * @param newsizptr a variable to receive the size of the new string
 *
 */
static void JSON_unescaped_string(const Parsing_State* state,
                                  char** newstrptr, size_t* newsizptr) {
    const char* instr = state->filestr + state->currtok->start;
    size_t inlen = state->currtok->end - state->currtok->start;
    char* bufptr = xrealloc(NULL, inlen + 1);
    size_t buflen = 0;
    const char* index = instr;

    memset(bufptr, 0, inlen + 1);

    while (index < instr + inlen && *index != '\"') {
        if (*index != '\\') {
            bufptr[buflen] = *index;
            buflen++;
            index++;
        } else {
            index++;
            switch (*index) {
            case '\\':
                bufptr[buflen] = '\\';
                buflen++;
                index++;
                break;
            case '/':
                bufptr[buflen] = '/';
                buflen++;
                index++;
                break;
            case 'b':
                bufptr[buflen] = '\b';
                buflen++;
                index++;
                break;
            case 'f':
                bufptr[buflen] = '\f';
                buflen++;
                index++;
                break;
            case 'n':
                bufptr[buflen] = '\n';
                buflen++;
                index++;
                break;
            case 'r':
                bufptr[buflen] = '\r';
                buflen++;
                index++;
                break;
            case 't':
                bufptr[buflen] = '\t';
                buflen++;
                index++;
                break;
            case 'u':
                index++;
                index += append_unicode(index, bufptr, &buflen);
                break;
            default:
                bufptr[buflen] = *index;
                buflen++;
                index++;
            }
        }
    }

    (*newsizptr) = buflen;
    (*newstrptr) = bufptr;
}

/*---------------------- OBJECT MODEL PARSING --------------------------*/

static void parse_array(ELTN_Emitter * emitter, Parsing_State * state,
                        bool is_def_table);

/**
 * A Cell has a "type" (string) and a "value" (string, number, boolean, null,
 * or a JSON Array of Pairs)
 *
 * @param emitter an ELTN_Emitter to capture JSON data as ELTN
 * @param state an encapsulation of all fields required for jsmn parsing
 * @param is_def_table whether the Cell is in an ELTN Definition Table
 * @param is_key whether the Cell was the "key" in an ELTN "pair".
 */
static void parse_cell(ELTN_Emitter* emitter, Parsing_State* state,
                       bool is_def_table, bool is_key) {
    char* str = NULL;
    size_t len = 0;
    ELTN_Event event = ELTN_STREAM_START;

    ASSERT_OBJECT(state, "ELTN_Cell");
    ASSERT_JSON(state->currtok->size == 2, "ELTN_Cell");
    next_token(state);
    ASSERT_STRING(state, "type");
    next_token(state);
    if (is_string(state, "string")) {
        if (is_key) {
            if (is_def_table) {
                event = ELTN_DEF_NAME;
            } else {
                event = ELTN_KEY_STRING;
            }
        } else {
            event = ELTN_VALUE_STRING;
        }
    } else if (is_string(state, "number")) {
        if (is_key) {
            event = ELTN_KEY_NUMBER;
        } else {
            event = ELTN_VALUE_NUMBER;
        }
    } else if (is_string(state, "integer")) {
        if (is_key) {
            event = ELTN_KEY_INTEGER;
        } else {
            event = ELTN_VALUE_INTEGER;
        }
    } else if (is_string(state, "boolean")) {
        event = ELTN_VALUE_TRUE;    // or FALSE
    } else if (is_string(state, "nil")) {
        event = ELTN_VALUE_NIL;
    } else if (is_string(state, "table")) {
        event = ELTN_TABLE_START;   // and END
    }
    next_token(state);
    ASSERT_STRING(state, "value");
    next_token(state);
    switch (event) {
    case ELTN_DEF_NAME:
        JSON_unescaped_string(state, &str, &len);
        ELTN_Emitter_def_name(emitter, str, len);
        free(str);
        next_token(state);
        break;
    case ELTN_KEY_STRING:
        JSON_unescaped_string(state, &str, &len);
        ELTN_Emitter_key_string(emitter, str, len);
        free(str);
        next_token(state);
        break;
    case ELTN_KEY_NUMBER:
        ELTN_Emitter_key_number(emitter, JSON_number(state));
        next_token(state);
        break;
    case ELTN_KEY_INTEGER:
        ELTN_Emitter_key_integer(emitter, JSON_integer(state));
        next_token(state);
        break;
    case ELTN_VALUE_STRING:
        JSON_unescaped_string(state, &str, &len);
        ELTN_Emitter_value_string(emitter, str, len);
        free(str);
        next_token(state);
        break;
    case ELTN_VALUE_NUMBER:
        ELTN_Emitter_value_number(emitter, JSON_number(state));
        next_token(state);
        break;
    case ELTN_VALUE_INTEGER:
        ELTN_Emitter_value_integer(emitter, JSON_integer(state));
        next_token(state);
        break;
    case ELTN_VALUE_TRUE:
    case ELTN_VALUE_FALSE:
        ELTN_Emitter_value_boolean(emitter, JSON_boolean(state));
        next_token(state);
        break;
    case ELTN_VALUE_NIL:
        ELTN_Emitter_value_nil(emitter);
        next_token(state);
        break;
    case ELTN_TABLE_START:
    case ELTN_TABLE_END:
        ELTN_Emitter_table_start(emitter);
        parse_array(emitter, state, false);
        ELTN_Emitter_table_end(emitter);
        break;
    default:
        break;
    }
}

/**
 * A Pair has an (optional) "key" Cell and a (required) "value" Cell.
 *
 * @param emitter an ELTN_Emitter to capture JSON data as ELTN
 * @param state an encapsulation of all fields required for jsmn parsing
 * @param is_def_table whether the Pair is in an ELTN Definition Table
 */
static void parse_pair(ELTN_Emitter* emitter, Parsing_State* state,
                       bool is_def_table) {
    const size_t pair_size = state->currtok->size;

    ASSERT_OBJECT(state, "ELTN_Pair");
    ASSERT_JSON(pair_size <= 2, "ELTN_Pair");
    ASSERT_JSON(pair_size >= 1, "ELTN_Pair");
    next_token(state);
    // Get the "key"
    if (pair_size == 2) {
        ASSERT_STRING(state, "key");
        next_token(state);
        parse_cell(emitter, state, is_def_table, true);
    }
    // Get the "value"
    ASSERT_STRING(state, "value");
    next_token(state);
    parse_cell(emitter, state, is_def_table, false);
}

/**
 * An Array is a standard JSON object, but in our schema it only holds
 * Pairs.
 *
 * @param emitter an ELTN_Emitter to capture JSON data as ELTN
 * @param state an encapsulation of all fields required for jsmn parsing
 * @param is_def_table whether the Pair is in an ELTN Definition Table
 */
static void parse_array(ELTN_Emitter* emitter, Parsing_State* state,
                        bool is_def_table) {
    const int array_length = state->currtok->size;
    int i;

    ASSERT_ARRAY(state, "Array");
    next_token(state);
    for (i = 0; i < array_length; i++) {
        parse_pair(emitter, state, is_def_table);
    }
}

/**
 * A Table is a special kind of Cell that contains an Array of Pairs
 * as its "value".
 */
static void parse_table(ELTN_Emitter* emitter, Parsing_State* state) {
    bool is_def_table = false;

    ASSERT_OBJECT(state, "ELTN_Table_Cell");
    ASSERT_JSON(state->currtok->size == 2, "ELTN_Table_Cell");
    next_token(state);
    ASSERT_STRING(state, "type");
    next_token(state);
    if (is_string(state, "def-table")) {
        is_def_table = true;
    } else {
        ASSERT_STRING(state, "table");
    }
    next_token(state);
    ASSERT_STRING(state, "value");
    next_token(state);
    if (!is_def_table) {
        ELTN_Emitter_table_start(emitter);
    }
    parse_array(emitter, state, is_def_table);
    if (!is_def_table) {
        ELTN_Emitter_table_end(emitter);
    }
}

/**
 * Walk the JSMN token buffer and derive ELTN_Emitter events from them.
 *
 * @param emitter the emitter to be written to
 * @param filestr the original parsed string
 * @param filesiz the size of the parsed string
 * @param tok the JSMN token buffer
 * @param tokcount the number of unconsumed tokens left in @p tok
 *
 * @return number of tokens consumed in the invocation
 */
static void process_json_tokens(ELTN_Emitter* emitter,
                                const char* filestr, const size_t filesiz,
                                jsmntok_t* tok, const size_t tokcount) {
    Parsing_State state;

    state.filestr = filestr;
    state.filesiz = filesiz;
    state.currtok = tok;
    state.count = tokcount;

    parse_table(emitter, &state);
}

/**
 * Read an entire file into a single, null-terminated C string.
 *
 * @param fp the file to be read
 * @param filestrptr the newly allocated string with the file's contents
 * @param filesizptr the newly allocated string's length, which doesn't
 *                   include the null at the end
 */
static void read_into_string(FILE* fp, char** filestrptr, size_t* filesizptr) {
    size_t nread;
    size_t filesiz = 0;
    size_t filecap = 0;
    char* filestr = NULL;
    char tmpbuffer[INIT_BUFFER_SIZE] = { 0 };

    do {
        nread = fread(tmpbuffer, 1, sizeof(tmpbuffer) - 1, fp);
        if (filesiz + nread + 1 >= filecap) {
            filestr = xrealloc(filestr, filecap + INIT_BUFFER_SIZE);
            filecap += INIT_BUFFER_SIZE;
        }
        strncpy(filestr + filesiz, tmpbuffer, nread);
        filesiz += nread;
    } while (nread > 0 && !feof(stdin));

    filestr[filesiz] = '\0';

    (*filestrptr) = filestr;
    (*filesizptr) = filesiz;
}

/**
 * Run the jsmn parser over the file text.  This initializes an array of tokens we
 * allocate dynamically through repeated guesses at the number required.
 *
 * @param pptr a pointer to the jsmn parser
 * @param filestr the entire text of the file as a string
 * @param filesiz the length of @p filestr
 * @param tok a pointer to the pointer to the array of jsmn tokens
 */
static void parse_json(jsmn_parser* pptr, const char* filestr,
                       const size_t filesiz, jsmntok_t** tok) {
    unsigned int tokcount = 8;

    do {
        int parser_result;

        *tok = xrealloc(*tok, tokcount * sizeof(jsmntok_t));
        parser_result = jsmn_parse(pptr, filestr, filesiz, *tok, tokcount);

        if (parser_result >= 0) {
            break;
        }
        if (parser_result == JSMN_ERROR_NOMEM) {
            tokcount *= 2;
            continue;
        }
        /*
         * Invalid character or unexpected end of file
         */
        fprintf(stderr, "Cannot parse JSON (jsmn=%d); exiting...\n",
                parser_result);
        exit(EXIT_FAILURE);
    } while (true);
}

/**
 * The program's starting point: read a file from `stdin`, use jsmn to parse it,
 * walk the jsmn token buffer to derive ELTN events for an ELTN_Emitter,
 * then write the ELTN string to `stdout`.  Exits immediately if there's
 * an unresolvable problem with an exit code denoting the type of problem.
 * (This program fails fast when it encounters an error, since its sole
 * purpose is to convert one JSON document into ELTN and exit.  That means
 * it doesn't always clean up allocated memory first.)
 *
 * @return 0 on success, other codes via exit() on error
 */
int main(void) {
    ssize_t nwrite;
    size_t filesiz = 0;
    char* filestr = NULL;
    ELTN_Emitter* emitter;

    jsmn_parser p;
    jsmntok_t* tok = NULL;

    /*
     * Read all of stdin into a giant string
     */
    read_into_string(stdin, &filestr, &filesiz);

    /*
     * Parse JSON from the giant string with jsmn
     */
    jsmn_init(&p);

    parse_json(&p, filestr, filesiz, &tok);

    /*
     * Walk the parse tree with an ELTN_Emitter
     */
    emitter = ELTN_Emitter_new();

    if (emitter == NULL) {
        fprintf(stderr, "ERROR: Can't allocate an emitter; exiting.\n");
        exit(EXIT_FAILURE);
    }

    process_json_tokens(emitter, filestr, filesiz, tok, p.toknext);

    if (ELTN_Emitter_error_code(emitter) != ELTN_OK) {
        char* str = NULL;
        size_t len = 0;

        ELTN_Emitter_error_path(emitter, &str, &len);
        fprintf(stderr, "ERROR: %s before path %s\n",
                ELTN_Error_name(ELTN_Emitter_error_code(emitter)), str);
        free(str);
        exit(EXIT_FAILURE);
    }

    /*
     * Write the text to stdout
     */
    nwrite = ELTN_Emitter_write_file(emitter, stdout);
    if (nwrite < 0) {
        fprintf(stderr, "ERROR: Cannot write ELTN. Error Code: %s\n",
                ELTN_Error_name(ELTN_Emitter_error_code(emitter)));
        exit(EXIT_FAILURE);
    }

    if (emitter != NULL) {
        ELTN_Emitter_free(emitter);
    }

    free(filestr);
    filestr = NULL;
    filesiz = 0;

    free(tok);

    return EXIT_SUCCESS;
}
