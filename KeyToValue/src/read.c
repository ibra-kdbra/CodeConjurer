/* Lookups and typed access. */
#include "internal.h"

#include <limits.h>
#include <string.h>

/* ---- Keys ---- */

/* Finds an entry of the wanted kind; kind 0 means either. */
static k2v_status look_up(const k2v_doc *doc, const char *key, int kind, const node **entry)
{
    if (doc == NULL || key == NULL)
        return K2V_ERR_ARGUMENT;
    *entry = document_find(doc, key);
    if (*entry == NULL)
        return K2V_ERR_NO_KEY;
    if (kind != 0 && (int)(*entry)->kind != kind)
        return K2V_ERR_KIND;
    return K2V_OK;
}

size_t k2v_key_count(const k2v_doc *doc)
{
    return doc == NULL ? 0 : doc->keys.count;
}

bool k2v_has(const k2v_doc *doc, const char *key)
{
    const node *entry;

    return look_up(doc, key, 0, &entry) == K2V_OK;
}

k2v_status k2v_get_kind(const k2v_doc *doc, const char *key, k2v_kind *kind)
{
    const node *entry;
    k2v_status status = look_up(doc, key, 0, &entry);

    if (status != K2V_OK)
        return status;
    if (kind == NULL)
        return K2V_ERR_ARGUMENT;
    *kind = entry->kind;
    return K2V_OK;
}

k2v_status k2v_get_count(const k2v_doc *doc, const char *key, size_t *count)
{
    const node *entry;
    k2v_status status = look_up(doc, key, K2V_ARRAY, &entry);

    if (status != K2V_OK)
        return status;
    if (count == NULL)
        return K2V_ERR_ARGUMENT;
    *count = entry->count;
    return K2V_OK;
}

k2v_status k2v_get_line(const k2v_doc *doc, const char *key, size_t *line)
{
    const node *entry, *at;
    k2v_status status = look_up(doc, key, 0, &entry);
    size_t number = 1;

    if (status != K2V_OK)
        return status;
    if (line == NULL)
        return K2V_ERR_ARGUMENT;
    if (doc->lines_moved) {
        for (at = doc->first; at != entry; at = at->next)
            number += at->lines;
    } else {
        number = entry->line;
    }
    *line = number;
    return K2V_OK;
}

bool k2v_next(const k2v_doc *doc, k2v_cursor *cursor, k2v_entry *entry)
{
    const node *at;

    if (doc == NULL || cursor == NULL || entry == NULL)
        return false;
    if (!cursor->started) {
        at = doc->first;
        cursor->started = true;
        cursor->line = 1;
    } else {
        const node *previous = cursor->position;

        at = previous == NULL ? NULL : previous->next;
    }
    for (; at != NULL; at = at->next) {
        size_t line = cursor->line;

        cursor->line += at->lines;
        if (at->is_entry && !at->repeated) {
            entry->key = at->key;
            entry->kind = at->kind;
            entry->value = at->kind == K2V_SCALAR ? at->items[0].text : NULL;
            entry->count = at->kind == K2V_ARRAY ? at->count : 0;
            entry->line = line;
            cursor->position = at;
            return true;
        }
    }
    cursor->position = NULL;
    return false;
}

/* ---- Text ---- */

k2v_status k2v_get_string(const k2v_doc *doc, const char *key, const char **text, size_t *length)
{
    const node *entry;
    k2v_status status = look_up(doc, key, K2V_SCALAR, &entry);

    if (status != K2V_OK)
        return status;
    if (text == NULL)
        return K2V_ERR_ARGUMENT;
    *text = entry->items[0].text;
    if (length != NULL)
        *length = entry->items[0].length;
    return K2V_OK;
}

k2v_status k2v_get_item(const k2v_doc *doc, const char *key, size_t index, const char **text,
                        size_t *length)
{
    const node *entry;
    k2v_status status = look_up(doc, key, K2V_ARRAY, &entry);

    if (status != K2V_OK)
        return status;
    if (text == NULL)
        return K2V_ERR_ARGUMENT;
    if (index >= entry->count)
        return K2V_ERR_INDEX;
    *text = entry->items[index].text;
    if (length != NULL)
        *length = entry->items[index].length;
    return K2V_OK;
}

k2v_status k2v_copy_string(const k2v_doc *doc, const char *key, char **copy)
{
    const char *text;
    size_t length;
    k2v_status status = k2v_get_string(doc, key, &text, &length);
    char *made;

    if (copy != NULL)
        *copy = NULL;
    if (status != K2V_OK)
        return status;
    if (copy == NULL)
        return K2V_ERR_ARGUMENT;
    made = memory_new_copy(&doc->allocator, length + 1);
    if (made == NULL)
        return K2V_ERR_MEMORY;
    memcpy(made, text, length + 1);
    *copy = made;
    return K2V_OK;
}

k2v_status k2v_copy_strings(const k2v_doc *doc, const char *key, char ***copies, size_t *count)
{
    const node *entry;
    k2v_status status = look_up(doc, key, K2V_ARRAY, &entry);
    size_t size = 0, i;
    char **list, *room;

    if (copies != NULL)
        *copies = NULL;
    if (status != K2V_OK)
        return status;
    if (copies == NULL || count == NULL)
        return K2V_ERR_ARGUMENT;
    for (i = 0; i < entry->count; i++) {
        if (!size_add(&size, sizeof *list) || !size_add(&size, entry->items[i].length) ||
            !size_add(&size, 1))
            return K2V_ERR_MEMORY;
    }
    list = memory_new_copy(&doc->allocator, size);
    if (list == NULL)
        return K2V_ERR_MEMORY;
    room = (char *)(list + entry->count);
    for (i = 0; i < entry->count; i++) {
        list[i] = room;
        memcpy(room, entry->items[i].text, entry->items[i].length + 1);
        room += entry->items[i].length + 1;
    }
    *copies = list;
    *count = entry->count;
    return K2V_OK;
}

k2v_status k2v_get_decoded(const k2v_doc *doc, const char *key, char **text, size_t *length)
{
    const char *raw;
    size_t raw_length, decoded;
    k2v_status status = k2v_get_string(doc, key, &raw, &raw_length);
    char *made;

    if (text != NULL)
        *text = NULL;
    if (status != K2V_OK)
        return status;
    if (text == NULL)
        return K2V_ERR_ARGUMENT;
    made = memory_new_copy(&doc->allocator, raw_length + 1);
    if (made == NULL)
        return K2V_ERR_MEMORY;
    decoded = k2v_decode(raw, raw_length, made, raw_length + 1);
    *text = made;
    if (length != NULL)
        *length = decoded;
    return K2V_OK;
}

/* ---- Typed values ---- */

/* Converts text and, if out is not NULL, stores the result there. */
typedef k2v_status (*converter)(const char *text, void *out);

static k2v_status to_string(const char *text, void *out)
{
    if (out != NULL)
        *(const char **)out = text;
    return K2V_OK;
}

static k2v_status to_int64(const char *text, void *out)
{
    int64_t value;
    k2v_status status = k2v_parse_int64(text, &value);

    if (status == K2V_OK && out != NULL)
        *(int64_t *)out = value;
    return status;
}

static k2v_status to_int(const char *text, void *out)
{
    int64_t value;
    k2v_status status = k2v_parse_int64(text, &value);

    if (status == K2V_OK && (value < INT_MIN || value > INT_MAX))
        status = K2V_ERR_RANGE;
    if (status == K2V_OK && out != NULL)
        *(int *)out = (int)value;
    return status;
}

static k2v_status to_double(const char *text, void *out)
{
    double value;
    k2v_status status = k2v_parse_double(text, &value);

    if (status == K2V_OK && out != NULL)
        *(double *)out = value;
    return status;
}

static k2v_status to_bool(const char *text, void *out)
{
    return k2v_parse_bool(text, out);
}

static k2v_status get_value(const k2v_doc *doc, const char *key, converter convert, void *value)
{
    const char *text;
    k2v_status status = k2v_get_string(doc, key, &text, NULL);

    if (status != K2V_OK)
        return status;
    return value == NULL ? K2V_ERR_ARGUMENT : convert(text, value);
}

static k2v_status get_values(const k2v_doc *doc, const char *key, converter convert, void *items,
                             size_t item_size, size_t capacity, size_t *count, size_t *bad_index)
{
    const node *entry;
    k2v_status status = look_up(doc, key, K2V_ARRAY, &entry);
    size_t used, i;

    if (status != K2V_OK)
        return status;
    if (count == NULL || (items == NULL && capacity != 0))
        return K2V_ERR_ARGUMENT;
    used = entry->count < capacity ? entry->count : capacity;
    for (i = 0; i < used; i++) {
        status = convert(entry->items[i].text, NULL);
        if (status != K2V_OK) {
            if (bad_index != NULL)
                *bad_index = i;
            return status;
        }
    }
    for (i = 0; i < used; i++)
        convert(entry->items[i].text, (char *)items + i * item_size);
    *count = entry->count;
    return K2V_OK;
}

static size_t get_values_or(const k2v_doc *doc, const char *key, converter convert, void *items,
                            size_t item_size, size_t capacity, const void *fallback,
                            size_t fallback_count)
{
    size_t count;

    if (items == NULL)
        return 0;
    if (get_values(doc, key, convert, items, item_size, capacity, &count, NULL) != K2V_OK) {
        count = fallback == NULL ? 0 : fallback_count;
        if (count > capacity)
            count = capacity;
        if (count != 0)
            memmove(items, fallback, count * item_size); /* they may be the same */
    }
    return count < capacity ? count : capacity;
}

k2v_status k2v_get_int(const k2v_doc *doc, const char *key, int *value)
{
    return get_value(doc, key, to_int, value);
}

k2v_status k2v_get_int64(const k2v_doc *doc, const char *key, int64_t *value)
{
    return get_value(doc, key, to_int64, value);
}

k2v_status k2v_get_double(const k2v_doc *doc, const char *key, double *value)
{
    return get_value(doc, key, to_double, value);
}

k2v_status k2v_get_bool(const k2v_doc *doc, const char *key, bool *value)
{
    return get_value(doc, key, to_bool, value);
}

const char *k2v_string_or(const k2v_doc *doc, const char *key, const char *fallback)
{
    k2v_get_string(doc, key, &fallback, NULL);
    return fallback;
}

int k2v_int_or(const k2v_doc *doc, const char *key, int fallback)
{
    k2v_get_int(doc, key, &fallback);
    return fallback;
}

int64_t k2v_int64_or(const k2v_doc *doc, const char *key, int64_t fallback)
{
    k2v_get_int64(doc, key, &fallback);
    return fallback;
}

double k2v_double_or(const k2v_doc *doc, const char *key, double fallback)
{
    k2v_get_double(doc, key, &fallback);
    return fallback;
}

bool k2v_bool_or(const k2v_doc *doc, const char *key, bool fallback)
{
    k2v_get_bool(doc, key, &fallback);
    return fallback;
}

k2v_status k2v_get_strings(const k2v_doc *doc, const char *key, const char **items,
                           size_t capacity, size_t *count)
{
    return get_values(doc, key, to_string, items, sizeof *items, capacity, count, NULL);
}

k2v_status k2v_get_ints(const k2v_doc *doc, const char *key, int *items, size_t capacity,
                        size_t *count, size_t *bad_index)
{
    return get_values(doc, key, to_int, items, sizeof *items, capacity, count, bad_index);
}

k2v_status k2v_get_int64s(const k2v_doc *doc, const char *key, int64_t *items, size_t capacity,
                          size_t *count, size_t *bad_index)
{
    return get_values(doc, key, to_int64, items, sizeof *items, capacity, count, bad_index);
}

k2v_status k2v_get_doubles(const k2v_doc *doc, const char *key, double *items, size_t capacity,
                           size_t *count, size_t *bad_index)
{
    return get_values(doc, key, to_double, items, sizeof *items, capacity, count, bad_index);
}

size_t k2v_strings_or(const k2v_doc *doc, const char *key, const char **items, size_t capacity,
                      const char *const *fallback, size_t fallback_count)
{
    return get_values_or(doc, key, to_string, items, sizeof *items, capacity, fallback,
                         fallback_count);
}

size_t k2v_ints_or(const k2v_doc *doc, const char *key, int *items, size_t capacity,
                   const int *fallback, size_t fallback_count)
{
    return get_values_or(doc, key, to_int, items, sizeof *items, capacity, fallback,
                         fallback_count);
}

size_t k2v_int64s_or(const k2v_doc *doc, const char *key, int64_t *items, size_t capacity,
                     const int64_t *fallback, size_t fallback_count)
{
    return get_values_or(doc, key, to_int64, items, sizeof *items, capacity, fallback,
                         fallback_count);
}

size_t k2v_doubles_or(const k2v_doc *doc, const char *key, double *items, size_t capacity,
                      const double *fallback, size_t fallback_count)
{
    return get_values_or(doc, key, to_double, items, sizeof *items, capacity, fallback,
                         fallback_count);
}
