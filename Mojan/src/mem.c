#include "mem.h"

#include <stdlib.h>
#include <string.h>

static long fail_count = -1;
static bool fail_forever, has_failed;

void mem_fail_after(long count, bool forever)
{
    fail_count = count;
    fail_forever = forever;
    has_failed = false;
}

static bool must_fail(void)
{
    if (fail_count < 0)
        return false;
    if (fail_count > 0) {
        fail_count--;
        return false;
    }
    if (!fail_forever)
        fail_count = -1;
    has_failed = true;
    return true;
}

bool mem_has_failed(void)
{
    return has_failed;
}

void *mem_alloc(size_t size)
{
    return must_fail() ? NULL : malloc(size ? size : 1);
}

void *mem_resize(void *block, size_t size)
{
    return must_fail() ? NULL : realloc(block, size ? size : 1);
}

void mem_free(void *block)
{
    free(block);
}

bool mem_reserve(void *block, size_t *room, size_t need, size_t size)
{
    /* `block` is the address of a pointer of any object type; memcpy avoids aliasing. */
    void *old;
    size_t want;

    if (need <= *room)
        return true;
    want = *room + *room / 2;
    if (want < need)
        want = need;
    if (want < 16)
        want = 16;
    if (want > SIZE_MAX / 2 / size) {
        want = need;
        if (want > SIZE_MAX / 2 / size)
            return false;
    }
    memcpy(&old, block, sizeof old);
    old = mem_resize(old, want * size);
    if (!old)
        return false;
    memcpy(block, &old, sizeof old);
    *room = want;
    return true;
}
