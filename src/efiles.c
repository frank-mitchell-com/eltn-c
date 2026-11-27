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

#ifndef ELTN_NO_FILES

#include <stdio.h>
#include <stdlib.h>
#include <errno.h>

#define  ELTN_CORE	1
#include "eltn.h"

#define BUFSIZE   256


static int File_Reader(void* state, ELTN_Pool * pool, char** strptr,
                       size_t* sizeptr) {
    FILE* fp;
    char* rbuf;
    size_t nread;

    if (state == NULL || strptr == NULL || sizeptr == NULL) {
        return -1;
    }

    fp = (FILE *) state;

    (*strptr) = NULL;
    (*sizeptr) = 0;

    if (feof(fp)) {
        return 0;
    }

    rbuf = (char *)ELTN_Pool_alloc(pool, BUFSIZE * sizeof(char));

    if (rbuf == NULL) {
        return errno;
    }

    if (ferror(fp)) {
        clearerr(fp);
    }

    nread = fread(rbuf, sizeof(char), BUFSIZE, fp);

    if (nread == 0) {
        int error = errno;

        ELTN_Pool_free(pool, rbuf);
        return error;
    }
    (*strptr) = (char *)rbuf;
    (*sizeptr) = (size_t)nread;
    return 0;
}

ELTN_API ssize_t ELTN_Parser_read_file(ELTN_Parser* self, FILE* fp) {
    if (self == NULL || fp == NULL) {
        return -1;
    }

    return ELTN_Parser_read(self, File_Reader, fp);
}

static int File_Writer(void* state, const char* text, size_t size,
                       size_t* nwriteptr) {
    FILE* fp;

    if (state == NULL || text == NULL || nwriteptr == NULL) {
        return -1;
    }

    fp = (FILE *) state;

    if (ferror(fp)) {
        clearerr(fp);
    }

    if (size == 0) {
        int result = fflush(fp);
        return (result == 0) ? 0 : errno;
    }

    (*nwriteptr) = fwrite(text, sizeof(char), size, fp);

    return errno;
}

ELTN_API ssize_t ELTN_Emitter_write_file(ELTN_Emitter* self, FILE* fp) {
    if (self == NULL || fp == NULL) {
        return -1;
    }
    return ELTN_Emitter_write(self, File_Writer, fp);
}

#endif
