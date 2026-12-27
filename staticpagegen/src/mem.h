/*
 * Memory that is either there or ends the program.
 *
 * Every allocation goes through these functions. If memory runs out, or a size would overflow, the message
 * is printed, the function given to mem_on_failure() cleans up, and the process exits with code 1.
 */
#ifndef MEM_H
#define MEM_H

#include <stdbool.h>
#include <stddef.h>

/* Returns `size` zeroed bytes. */
void *mem_new(size_t size);

/* Resizes an array to `count` elements of `size` bytes. New elements are not initialised. */
void *mem_resize(void *old, size_t count, size_t size);

/* Makes room for one more element; `*capacity` grows geometrically. Returns the array. */
void *mem_grow(void *array, size_t used, size_t *capacity, size_t size);

/* Copies `length` bytes and adds a terminating NUL. */
char *mem_copy(const char *text, size_t length);

/* Adds two sizes; an overflow counts as "out of memory". */
size_t mem_sum(size_t a, size_t b);

/* Sets the function that removes temporary files when memory runs out. NULL removes it. */
void mem_on_failure(void (*cleanup)(void));

/* For tests: the allocation after `count` more successful ones fails, and so do all later ones. 0 turns it off. */
void mem_fail_after(unsigned long count);

/* A growing byte string. `data` is NUL-terminated as soon as something was added; start with {0}. */
struct buf {
    char *data;
    size_t len;
    size_t cap;
};

void buf_add(struct buf *b, const void *bytes, size_t length);
void buf_str(struct buf *b, const char *text);
void buf_byte(struct buf *b, char byte);
void buf_num(struct buf *b, long long number);
void buf_unum(struct buf *b, unsigned long long number);
/* Makes room for `extra` bytes behind the content without changing the length. */
void buf_reserve(struct buf *b, size_t extra);
void buf_clear(struct buf *b);
void buf_free(struct buf *b);
/* The content as a C string, also if nothing was added yet. */
const char *buf_text(const struct buf *b);

#endif
