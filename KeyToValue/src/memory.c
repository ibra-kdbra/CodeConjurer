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

k2v_allocator memory_allocator(const k2v_options *options)
{
    if (options != NULL && options->allocator != NULL && options->allocator->resize != NULL)
        return *options->allocator;
    return (k2v_allocator){ standard_resize, NULL };
}

void *memory_resize(const k2v_allocator *a, void *block, size_t size)
{
    return a->resize(a->context, block, size == 0 ? 1 : size);
}

void memory_release(const k2v_allocator *a, void *block)
{
    if (block != NULL)
        a->resize(a->context, block, 0);
}

/* Stored in front of blocks that the caller releases with k2v_free(). */
typedef union copy_header {
    k2v_allocator allocator;
    max_align_t alignment;
} copy_header;

void *memory_new_copy(const k2v_allocator *a, size_t size)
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

void k2v_free(void *memory)
{
    copy_header *header = memory;
    k2v_allocator allocator;

    if (memory == NULL)
        return;
    header--;
    allocator = header->allocator;
    memory_release(&allocator, header);
}
