/* A crit-bit tree over the keys of a document; see internal.h. */
#include "internal.h"

#include <string.h>

void index_init(key_index *index)
{
    memset(index, 0, sizeof *index);
    index->spare = NO_BRANCH;
}

void index_free(key_index *index, const k2v_allocator *a)
{
    memory_release(a, index->branches);
    index_init(index);
}

bool index_reserve(key_index *index, const k2v_allocator *a)
{
    size_t capacity, size = 0;
    tree_branch *grown;

    if (index->spare != NO_BRANCH || index->used < index->capacity)
        return true;
    capacity = index->capacity == 0 ? 16 : index->capacity;
    if (!size_add(&capacity, index->capacity) || !size_add_product(&size, capacity, sizeof *grown))
        return false;
    grown = memory_resize(a, index->branches, size);
    if (grown == NULL)
        return false;
    index->branches = grown;
    index->capacity = capacity;
    return true;
}

/* Keys count as followed by a zero byte, which no key contains, so that no key
 * is the beginning of another one. */
static unsigned byte_at(const char *key, size_t length, size_t at)
{
    return at < length ? (unsigned char)key[at] : 0;
}

static unsigned side_of(const tree_branch *branch, const char *key, size_t length)
{
    return (byte_at(key, length, branch->byte) & branch->mask) != 0;
}

node *index_find(const key_index *index, const char *key, size_t length)
{
    tree_link link = index->root;

    if (index->count == 0)
        return NULL;
    while (link.leaf == NULL) {
        const tree_branch *branch = &index->branches[link.branch];

        /* Everything below shares more bytes than the key has. */
        if (branch->byte > length)
            return NULL;
        link = branch->child[side_of(branch, key, length)];
    }
    if (link.leaf->key_length != length || memcmp(link.leaf->key, key, length) != 0)
        return NULL;
    return link.leaf;
}

/* An entry whose key shares as many leading bits with this key as any does. */
static const node *index_nearest(const key_index *index, const char *key, size_t length)
{
    tree_link link = index->root;

    while (link.leaf == NULL) {
        const tree_branch *branch = &index->branches[link.branch];

        if (branch->byte > length)
            return branch->any;
        link = branch->child[side_of(branch, key, length)];
    }
    return link.leaf;
}

static size_t take_branch(key_index *index)
{
    size_t taken = index->spare;

    if (taken != NO_BRANCH)
        index->spare = index->branches[taken].byte;
    else
        taken = index->used++;
    return taken;
}

void index_insert(key_index *index, node *entry)
{
    const char *key = entry->key;
    size_t length = entry->key_length;
    const node *near;
    size_t byte = 0, taken;
    unsigned difference, mask = 0x80;
    tree_link *link = &index->root;
    tree_branch *added;
    unsigned side;

    if (index->count++ == 0) {
        index->root.leaf = entry;
        return;
    }
    near = index_nearest(index, key, length);
    while (byte_at(key, length, byte) == byte_at(near->key, near->key_length, byte))
        byte++;
    difference = byte_at(key, length, byte) ^ byte_at(near->key, near->key_length, byte);
    while ((difference & mask) == 0)
        mask >>= 1;

    /* Branches for the same byte may come in any order: below all of them the
     * keys agree in that byte, and the new branch goes there. */
    while (link->leaf == NULL) {
        tree_branch *branch = &index->branches[link->branch];

        if (branch->byte > byte)
            break;
        link = &branch->child[side_of(branch, key, length)];
    }

    taken = take_branch(index);
    added = &index->branches[taken];
    side = (byte_at(key, length, byte) & mask) != 0;
    added->byte = byte;
    added->mask = (unsigned char)mask;
    added->any = entry;
    added->child[side] = (tree_link){ entry, 0 };
    added->child[!side] = *link;
    *link = (tree_link){ NULL, taken };
}

/* Follows the path to an entry and lets no branch on it refer to the entry. */
static void replace_any(key_index *index, const node *entry, node *by)
{
    tree_link link = index->root;

    while (link.leaf == NULL) {
        tree_branch *branch = &index->branches[link.branch];

        if (branch->any == entry)
            branch->any = by;
        link = branch->child[side_of(branch, entry->key, entry->key_length)];
    }
}

void index_replace(key_index *index, const node *entry, node *by)
{
    tree_link *link = &index->root;

    replace_any(index, entry, by);
    while (link->leaf == NULL) {
        tree_branch *branch = &index->branches[link->branch];

        link = &branch->child[side_of(branch, entry->key, entry->key_length)];
    }
    link->leaf = by;
}

void index_remove(key_index *index, const node *entry)
{
    tree_link *link = &index->root, *parent = NULL;
    tree_link sibling;
    size_t freed;

    if (--index->count == 0) {
        index->root = (tree_link){ NULL, 0 };
        return;
    }
    while (link->leaf == NULL) {
        tree_branch *branch = &index->branches[link->branch];

        parent = link;
        link = &branch->child[side_of(branch, entry->key, entry->key_length)];
    }

    freed = parent->branch;
    sibling = index->branches[freed].child[link == &index->branches[freed].child[0]];
    replace_any(index, entry,
                sibling.leaf != NULL ? sibling.leaf : index->branches[sibling.branch].any);
    *parent = sibling;
    index->branches[freed].byte = index->spare;
    index->spare = freed;
}
