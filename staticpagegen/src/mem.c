#include "platform.h"

#include "mem.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void (*failure_cleanup)(void);
static unsigned long allocations_left;
static bool allocations_limited;

static _Noreturn void out_of_memory(void)
{
    void (*cleanup)(void) = failure_cleanup;

    fputs(PROGRAM_NAME ": out of memory\n", stderr);
    /* The clean-up may allocate too. If that fails, the next run has to clean up instead. */
    failure_cleanup = NULL;
    allocations_limited = false;
    if (cleanup != NULL)
        cleanup();
    exit(1);
}

void mem_on_failure(void (*cleanup)(void))
{
    failure_cleanup = cleanup;
}

void mem_fail_after(unsigned long count)
{
    allocations_left = count;
    allocations_limited = count > 0;
}

static void *allocate(void *old, size_t size)
{
    void *memory;

    if (allocations_limited && allocations_left-- == 0)
        out_of_memory();
    memory = realloc(old, size > 0 ? size : 1);
    if (memory == NULL)
        out_of_memory();
    return memory;
}

void *mem_new(size_t size)
{
    return memset(allocate(NULL, size), 0, size);
}

void *mem_resize(void *old, size_t count, size_t size)
{
    if (size != 0 && count > SIZE_MAX / size)
        out_of_memory();
    return allocate(old, count * size);
}

void *mem_grow(void *array, size_t used, size_t *capacity, size_t size)
{
    size_t bigger;

    if (used < *capacity)
        return array;
    bigger = mem_sum(*capacity, *capacity < 8 ? 8 : *capacity);
    array = mem_resize(array, bigger, size);
    *capacity = bigger;
    return array;
}

char *mem_copy(const char *text, size_t length)
{
    char *copy = allocate(NULL, mem_sum(length, 1));

    if (length > 0)
        memcpy(copy, text, length);
    copy[length] = '\0';
    return copy;
}

size_t mem_sum(size_t a, size_t b)
{
    if (a > SIZE_MAX - b)
        out_of_memory();
    return a + b;
}

void buf_reserve(struct buf *b, size_t extra)
{
    size_t needed = mem_sum(mem_sum(b->len, extra), 1);
    size_t bigger;

    if (needed <= b->cap)
        return;
    bigger = b->cap < 64 ? 64 : b->cap;
    if (bigger <= SIZE_MAX / 2)
        bigger *= 2;
    if (bigger < needed)
        bigger = needed;
    b->data = allocate(b->data, bigger);
    b->cap = bigger;
}

void buf_add(struct buf *b, const void *bytes, size_t length)
{
    buf_reserve(b, length);
    if (length > 0)
        memcpy(b->data + b->len, bytes, length);
    b->len += length;
    b->data[b->len] = '\0';
}

void buf_str(struct buf *b, const char *text)
{
    buf_add(b, text, strlen(text));
}

void buf_byte(struct buf *b, char byte)
{
    buf_add(b, &byte, 1);
}

void buf_unum(struct buf *b, unsigned long long number)
{
    char digits[3 * sizeof number + 1];
    size_t at = sizeof digits;

    do {
        digits[--at] = (char)('0' + number % 10);
        number /= 10;
    } while (number > 0);
    buf_add(b, digits + at, sizeof digits - at);
}

void buf_num(struct buf *b, long long number)
{
    if (number < 0) {
        buf_byte(b, '-');
        buf_unum(b, 0ULL - (unsigned long long)number);
    } else {
        buf_unum(b, (unsigned long long)number);
    }
}

void buf_clear(struct buf *b)
{
    b->len = 0;
    if (b->data != NULL)
        b->data[0] = '\0';
}

void buf_free(struct buf *b)
{
    free(b->data);
    memset(b, 0, sizeof *b);
}

const char *buf_text(const struct buf *b)
{
    return b->data != NULL ? b->data : "";
}
