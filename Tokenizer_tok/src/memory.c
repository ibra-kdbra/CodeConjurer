#include "internal.h"

#include <stdlib.h>

bool size_add(size_t *sum, size_t more)
{
    if (more > SIZE_MAX - *sum)
        return false;
    *sum += more;
    return true;
}

bool size_add_product(size_t *sum, size_t a, size_t b)
{
    if (b != 0 && a > SIZE_MAX / b)
        return false;
    return size_add(sum, a * b);
}

static void *standard_resize(void *context, void *block, size_t size)
{
    (void)context;
    if (size == 0) {
        free(block);
        return NULL;
    }
    return realloc(block, size);
}

tok_allocator memory_allocator(const tok_allocator *wanted)
{
    if (wanted != NULL && wanted->resize != NULL)
        return *wanted;
    return (tok_allocator){ standard_resize, NULL };
}

void *memory_resize(const tok_allocator *a, void *block, size_t size)
{
    return a->resize(a->context, block, size == 0 ? 1 : size);
}

void memory_release(const tok_allocator *a, void *block)
{
    if (block != NULL)
        a->resize(a->context, block, 0);
}

void *memory_grow(const tok_allocator *a, void *items, size_t used, size_t *capacity,
                  size_t item_size)
{
    size_t wanted = *capacity == 0 ? 16 : *capacity, size = 0;
    void *grown;

    if (used < *capacity)
        return items;
    if (!size_add(&wanted, *capacity) || !size_add_product(&size, wanted, item_size))
        return NULL;
    grown = memory_resize(a, items, size);
    if (grown != NULL)
        *capacity = wanted;
    return grown;
}

/* Stored in front of blocks that the caller releases with tok_free(). */
typedef union copy_header {
    tok_allocator allocator;
    max_align_t alignment;
} copy_header;

void *memory_new_copy(const tok_allocator *a, size_t size)
{
    copy_header *header;

    if (!size_add(&size, sizeof *header))
        return NULL;
    header = memory_resize(a, NULL, size);
    if (header == NULL)
        return NULL;
    header->allocator = *a;
    return header + 1;
}

void tok_free(void *memory)
{
    copy_header *header = memory;
    tok_allocator allocator;

    if (memory == NULL)
        return;
    header--;
    allocator = header->allocator;
    memory_release(&allocator, header);
}
