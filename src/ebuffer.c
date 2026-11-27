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

#define ELTN_CORE 1
#include "eltn.h"
#include "ebuffer.h"
#include "ealloc.h"
#include "econv.h"

#define INIT_BUF_SIZE 1024

/**************************** ELTN_Buffer ***********************************/

struct ELTN_Buffer {
    intptr_t _reserved;
    ELTN_Pool* pool;
    ELTN_Reader reader;
    void* reader_state;

    char8_t* buffer;
    int bufsize;
    char8_t* head;
    char8_t* tail;
    size_t length;
    bool eof;

    ELTN_Byte_Order byteorder;
};

void ELTN_Buffer_free(ELTN_Buffer* self) {
    ELTN_Pool* h = self->pool;

    if (self->buffer != NULL) {
        ELTN_free(h, self->buffer);
    }
    ELTN_free(h, self);
    ELTN_Pool_release(&h);
}

ELTN_Buffer* ELTN_Buffer_new_with_pool(ELTN_Pool* pool) {
    ELTN_Buffer* result = (ELTN_Buffer *) ELTN_alloc(pool, sizeof(ELTN_Buffer));

    if (result == NULL) {
        return NULL;
    }
    memset(result, 0, sizeof(ELTN_Buffer));
    result->pool = pool;
    ELTN_Pool_acquire(&(result->pool));

    result->bufsize = INIT_BUF_SIZE;
    result->buffer = (char8_t *) ELTN_alloc(pool, result->bufsize);
    if (result->buffer == NULL) {
        ELTN_Buffer_free(result);
        return NULL;
    }
    memset(result->buffer, 0, INIT_BUF_SIZE);
    result->head = result->buffer;
    result->tail = result->buffer;
    result->length = 0;
    result->eof = false;
    result->byteorder = ELTN_UNDEFINED;

    return result;
}

inline size_t ELTN_Buffer_length(ELTN_Buffer* self) {
    return self->length;
}

ELTN_API size_t ELTN_Buffer_capacity(ELTN_Buffer* self) {
    return self->bufsize;
}

ELTN_API bool ELTN_Buffer_set_capacity(ELTN_Buffer* self, size_t newcap) {
    const size_t length = ELTN_Buffer_length(self);

    if (newcap <= length) {
        return false;
    }

    if (length == 0) {
        char8_t* newbuf =
            (char8_t *) ELTN_realloc(self->pool, self->buffer, newcap);

        if (newbuf == NULL) {
            return false;
        }
        self->buffer = newbuf;
        self->head = newbuf;
        self->tail = newbuf;
        self->bufsize = newcap;
    } else {
        char8_t* newbuf = (char8_t *) ELTN_alloc(self->pool, newcap);

        if (newbuf == NULL) {
            return false;
        }
        if (self->head < self->tail) {
            memcpy(newbuf, self->head, length);
        } else {
            size_t taillen = self->tail - self->buffer;
            size_t headlen = length - taillen;

            memcpy(newbuf, self->head, headlen);
            memcpy(newbuf + headlen, self->buffer, taillen);
        }
        ELTN_free(self->pool, self->buffer);
        self->buffer = newbuf;
        self->head = newbuf;
        self->tail = newbuf + length;
        self->bufsize = newcap;
    }
    return true;
}

ELTN_API bool ELTN_Buffer_is_empty(ELTN_Buffer* self) {
    return self->length == 0;
}

ELTN_API bool ELTN_Buffer_is_closed(ELTN_Buffer* self) {
    return self->eof;
}

static ssize_t read_into_buffer(ELTN_Buffer* self) {
    ssize_t writeresult = 0;
    size_t readsize = 0;
    char* text = NULL;
    int errcode =
        self->reader(self->reader_state, self->pool, &text, &readsize);

    if (text == NULL) {
        self->eof = true;
        return -1;
    }

    writeresult = ELTN_Buffer_write(self, text, readsize);
    ELTN_Pool_free(self->pool, text);

    if (errcode != 0) {
        self->eof = true;
        return -1;
    }

    if (writeresult < 0) {
        self->eof = true;
        return writeresult;
    }

    return readsize;
}

ssize_t ELTN_Buffer_read(ELTN_Buffer* self, ELTN_Reader reader,
                         void* reader_state) {
    if (!reader) {
        return -1;
    }

    self->reader = reader;
    self->reader_state = reader_state;

    return read_into_buffer(self);
}

ELTN_API ssize_t ELTN_Buffer_write(ELTN_Buffer* self, const char* text,
                                   size_t len) {
    const size_t currlen = ELTN_Buffer_length(self);
    size_t skip = 0;
    size_t convlen = 0;
    char8_t* convtext = NULL;
    bool convfree = false;

    /*
     * Buffer is closed; exit immediately.
     */
    if (self->eof) {
        return -1;
    }

    /*
     * Determine the byte order of the text, if not already inferred.
     */
    if (self->byteorder == ELTN_UNDEFINED) {
        self->byteorder =
            ELTN_Conv_byte_order(len, (const char8_t *)text, &skip);
    }

    /*
     * Convert the string to ASCII/UTF-8 if needed.
     * Copying to a temporary buffer is sub-optimal in the common case of
     * UTF-8 or ASCII input, with or without a BOM.
     */
    if (self->byteorder == ELTN_UNKNOWN) {
        convtext = (char8_t *) text;
        convlen = (size_t)len;
        convfree = false;
    } else if (self->byteorder == ELTN_BYTE) {
        convtext = (char8_t *) (text + skip);
        convlen = (size_t)len - skip;
        convfree = false;
    } else {
        size_t bufsize = len * 4;
        size_t nread, nwrite;

        do {
            convtext = ELTN_realloc(self->pool, convtext, bufsize);
            memset(convtext, 0, convlen);
            ELTN_Conv_to_char8(self->byteorder,
                               len, (char8_t *) (text + skip),
                               bufsize, convtext, &nread, &nwrite);
        } while (nread < len);
        /*
           nwrite includes the null character 
         */
        convlen = nwrite - 1;
        convfree = true;
    }

    /*
     * Increase capacity based on the CONVERTED string.
     * In multithreaded variant, would block until buffer read instead.
     */
    if (currlen + convlen >= ELTN_Buffer_capacity(self)) {
        bool status = ELTN_Buffer_set_capacity(self, (currlen + convlen) * 2);

        if (!status) {
            if (convfree) {
                ELTN_free(self->pool, convtext);
            }
            return -1;
        }
    }

    /*
     * Add new bytes to the ring buffer.
     */
    if (self->tail + convlen < self->buffer + self->bufsize) {
        memmove(self->tail, convtext, convlen);
        self->tail += convlen;
    } else {
        size_t headlen = self->buffer + self->bufsize - self->tail;
        size_t taillen = convlen - headlen;

        memmove(self->tail, convtext, headlen);
        memmove(self->buffer, convtext + headlen, taillen);
        self->tail = self->buffer + taillen;
    }
    self->length += convlen;
    if (convfree) {
        ELTN_free(self->pool, convtext);
    }
    return convlen;
}

ELTN_API void ELTN_Buffer_close(ELTN_Buffer* self) {
    self->eof = true;
}

static int32_t next_byte(ELTN_Buffer* self, bool consume) {
    if (self->head == self->tail) {
        return -1;
    }
    char8_t c = *(self->head);

    if (consume) {
        self->length--;
        self->head++;
        if (self->head >= self->buffer + self->bufsize) {
            self->head = self->buffer;
        }
    }
    return c;
}

static bool ensure_more_bytes(ELTN_Buffer* self) {
    if (self->eof) {
        return false;
    }

    if (self->reader == NULL) {
        return false;
    }

    while (ELTN_Buffer_length(self) == 0) {
        if (read_into_buffer(self) < 0) {
            return false;
        }
    }
    return true;
}

int32_t ELTN_Buffer_next_char(void* state, bool consume) {
    ELTN_Buffer* self = (ELTN_Buffer *) state;

    if (ELTN_Buffer_length(self) == 0) {
        if (!ensure_more_bytes(self)) {
            return -1;
        }
    }

    return next_byte(self, consume);
}
