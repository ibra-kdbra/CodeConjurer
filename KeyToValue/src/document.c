/* The document: loading, changing and writing. */
#include "internal.h"

#include <string.h>

static const char BOM[] = "\xEF\xBB\xBF";
#define BOM_LENGTH 3

static bool starts_with_bom(const char *text, size_t length)
{
    return length >= BOM_LENGTH && memcmp(text, BOM, BOM_LENGTH) == 0;
}

static char *put_bytes(char *to, const char *from, size_t length)
{
    if (length != 0)
        memcpy(to, from, length);
    return to + length;
}

static char *put_line_end(char *to, line_end end)
{
    if (end == END_CRLF)
        *to++ = '\r';
    if (end != END_NONE)
        *to++ = '\n';
    return to;
}

/* ---- Nodes ---- */

static node *run_new(const k2v_allocator *a, size_t text_size)
{
    size_t size = sizeof(node);
    node *run;

    if (!size_add(&size, text_size))
        return NULL;
    run = memory_resize(a, NULL, size);
    if (run != NULL)
        memset(run, 0, sizeof *run);
    return run;
}

/*
 * An entry with room behind it for its items, the copy of its key and "extra"
 * more bytes. *room is set to those bytes. The items are left to the caller.
 */
static node *entry_new(const k2v_allocator *a, const char *key, size_t key_length, k2v_kind kind,
                       size_t count, size_t extra, char **room)
{
    size_t size = sizeof(node);
    node *entry;

    if (!size_add_product(&size, count, sizeof(piece)) || !size_add(&size, key_length) ||
        !size_add(&size, 1) || !size_add(&size, extra))
        return NULL;
    entry = memory_resize(a, NULL, size);
    if (entry == NULL)
        return NULL;
    memset(entry, 0, sizeof *entry);
    entry->is_entry = true;
    entry->lines = 1;
    entry->kind = kind;
    entry->count = count;
    entry->items = (piece *)(entry + 1);
    *room = (char *)(entry->items + count);
    entry->key = *room;
    entry->key_length = key_length;
    *room = put_bytes(*room, key, key_length);
    *(*room)++ = '\0';
    entry->same_last = entry;
    return entry;
}

static char *entry_put_item(node *entry, size_t index, piece item, char *room)
{
    entry->items[index] = (piece){ room, item.length };
    room = put_bytes(room, item.text, item.length);
    *room++ = '\0';
    return room;
}

static void link_last(k2v_doc *doc, node *added)
{
    added->previous = doc->last;
    added->next = NULL;
    if (doc->last != NULL)
        doc->last->next = added;
    else
        doc->first = added;
    doc->last = added;
}

static void unlink_node(k2v_doc *doc, node *gone)
{
    if (gone->previous != NULL)
        gone->previous->next = gone->next;
    else
        doc->first = gone->next;
    if (gone->next != NULL)
        gone->next->previous = gone->previous;
    else
        doc->last = gone->previous;
}

/* Adds a node made by a change, which always starts on a new line. */
static void append_change(k2v_doc *doc, node *added)
{
    node *last = doc->last;

    if (last != NULL && last->end == END_NONE) {
        /* A final CR is part of the line. In front of a single LF it would
         * become part of the line ending and could turn the line into an
         * entry that was not there before. */
        last->end = last->text[last->length - 1] == '\r' ? END_CRLF : doc->default_end;
    }
    added->end = doc->default_end;
    added->line = doc->line_count + 1;
    doc->line_count += added->lines;
    link_last(doc, added);
}

/* ---- Creating and loading ---- */

static k2v_doc *document_new(const k2v_allocator *a)
{
    k2v_doc *doc = memory_resize(a, NULL, sizeof *doc);

    if (doc != NULL) {
        memset(doc, 0, sizeof *doc);
        doc->allocator = *a;
        doc->default_end = END_LF;
        index_init(&doc->keys);
    }
    return doc;
}

void k2v_doc_free(k2v_doc *doc)
{
    k2v_allocator a;
    node *at, *next;

    if (doc == NULL)
        return;
    a = doc->allocator;
    for (at = doc->first; at != NULL; at = next) {
        next = at->next;
        memory_release(&a, at);
    }
    index_free(&doc->keys, &a);
    memory_release(&a, doc->diagnostics);
    memory_release(&a, doc->source);
    memory_release(&a, doc);
}

static bool add_diagnostic(k2v_doc *doc, k2v_diagnostic added)
{
    if (doc->diagnostic_count == doc->diagnostic_capacity) {
        size_t capacity = doc->diagnostic_capacity == 0 ? 4 : doc->diagnostic_capacity;
        size_t size = 0;
        k2v_diagnostic *grown;

        if (!size_add(&capacity, doc->diagnostic_capacity) ||
            !size_add_product(&size, capacity, sizeof *grown))
            return false;
        grown = memory_resize(&doc->allocator, doc->diagnostics, size);
        if (grown == NULL)
            return false;
        doc->diagnostics = grown;
        doc->diagnostic_capacity = capacity;
    }
    doc->diagnostics[doc->diagnostic_count++] = added;
    return true;
}

/* Adds a line that is not an entry, to the run before it if there is one. */
static bool load_other(k2v_doc *doc, const char *text, size_t length, line_end end)
{
    node *run = doc->last;

    if (run == NULL || run->is_entry) {
        run = run_new(&doc->allocator, 0);
        if (run == NULL)
            return false;
        run->text = text;
        run->line = doc->line_count;
        link_last(doc, run);
    }
    run->length = (size_t)(text + length - run->text);
    run->end = end;
    run->lines++;
    return true;
}

static bool load_entry(k2v_doc *doc, const char *text, size_t length, line_end end,
                       const line_parts *parts)
{
    const char *key = text + parts->key_start;
    size_t at = parts->value_start, i;
    node *entry, *effective;
    char *room;

    if (parts->tab_at_edge) {
        k2v_diagnostic tab = { K2V_WARNING, K2V_ISSUE_TAB_AT_KEY_EDGE, doc->line_count,
                               parts->tab_at + 1, 0 };

        if (!add_diagnostic(doc, tab))
            return false;
    }

    /* The two quotes of an item make up for the zero byte of its copy, so the
     * length of the value is enough room for all of them. */
    entry = entry_new(&doc->allocator, key, parts->key_length, parts->kind, parts->count,
                      parts->value_length, &room);
    if (entry == NULL)
        return false;
    for (i = 0; i < parts->count; i++)
        room = entry_put_item(entry, i, line_next_quoted(text, &at), room);
    entry->text = text;
    entry->length = length;
    entry->end = end;
    entry->line = doc->line_count;
    entry->value_start = parts->value_start;
    entry->value_length = parts->value_length;
    link_last(doc, entry); /* the document releases it from here on */

    effective = index_find(&doc->keys, entry->key, entry->key_length);
    if (effective != NULL) {
        k2v_diagnostic again = { K2V_WARNING, K2V_ISSUE_REPEATED_KEY, doc->line_count,
                                 parts->key_start + 1, effective->line };

        entry->repeated = true;
        effective->same_last->same_next = entry;
        effective->same_last = entry;
        return add_diagnostic(doc, again);
    }
    if (!index_reserve(&doc->keys, &doc->allocator))
        return false;
    index_insert(&doc->keys, entry);
    return true;
}

static k2v_status load_lines(k2v_doc *doc, size_t size, bool strict, k2v_diagnostic *first_error)
{
    size_t at = doc->has_bom ? BOM_LENGTH : 0;
    bool end_seen = false;

    while (at < size) {
        const char *text = doc->source + at;
        const char *line_feed = memchr(text, '\n', size - at);
        size_t length = line_feed != NULL ? (size_t)(line_feed - text) : size - at;
        line_end end = line_feed != NULL ? END_LF : END_NONE;
        line_parts parts;

        at += length + (line_feed != NULL);
        if (line_feed != NULL && length > 0 && text[length - 1] == '\r') {
            length--;
            end = END_CRLF;
        }
        if (!end_seen && end != END_NONE) {
            doc->default_end = end;
            end_seen = true;
        }
        doc->line_count++;

        line_scan(text, length, &parts);
        if (parts.type == LINE_ENTRY) {
            if (!load_entry(doc, text, length, end, &parts))
                return K2V_ERR_MEMORY;
            continue;
        }
        if (parts.type == LINE_BAD) {
            k2v_diagnostic error = { K2V_ERROR, parts.issue, doc->line_count, parts.issue_at + 1,
                                     0 };

            if (strict) {
                *first_error = error;
                return K2V_ERR_SYNTAX;
            }
            if (!add_diagnostic(doc, error))
                return K2V_ERR_MEMORY;
        }
        if (!load_other(doc, text, length, end))
            return K2V_ERR_MEMORY;
    }
    return K2V_OK;
}

k2v_status document_adopt(const k2v_allocator *a, char *text, size_t size, bool strict,
                          k2v_doc **out, k2v_error *error)
{
    k2v_error problem = { K2V_ERR_MEMORY, 0, { 0, K2V_ISSUE_NONE, 0, 0, 0 } };
    k2v_doc *doc = document_new(a);

    if (doc == NULL) {
        memory_release(a, text);
    } else {
        doc->source = text;
        doc->has_bom = starts_with_bom(text, size);
        problem.status = load_lines(doc, size, strict, &problem.diagnostic);
        if (problem.status != K2V_OK) {
            k2v_doc_free(doc);
            doc = NULL;
        }
    }
    *out = doc;
    if (error != NULL)
        *error = problem;
    return problem.status;
}

k2v_status k2v_new(const k2v_options *options, k2v_doc **doc)
{
    k2v_allocator a = memory_allocator(options);

    if (doc == NULL)
        return K2V_ERR_ARGUMENT;
    *doc = document_new(&a);
    return *doc != NULL ? K2V_OK : K2V_ERR_MEMORY;
}

k2v_status k2v_load(const void *data, size_t size, const k2v_options *options, k2v_doc **doc,
                    k2v_error *error)
{
    k2v_allocator a = memory_allocator(options);
    k2v_error problem = { K2V_ERR_ARGUMENT, 0, { 0, K2V_ISSUE_NONE, 0, 0, 0 } };

    if (doc != NULL)
        *doc = NULL;
    if (doc != NULL && options != NULL && options->max_size != 0 && size > options->max_size) {
        problem.status = K2V_ERR_SIZE;
    } else if (doc != NULL && (data != NULL || size == 0)) {
        char *text = memory_resize(&a, NULL, size);

        if (text != NULL) {
            put_bytes(text, data, size);
            return document_adopt(&a, text, size, options != NULL && options->strict, doc, error);
        }
        problem.status = K2V_ERR_MEMORY;
    }
    if (error != NULL)
        *error = problem;
    return problem.status;
}

/* ---- Changing ---- */

node *document_find(const k2v_doc *doc, const char *key)
{
    return index_find(&doc->keys, key, strlen(key));
}

/* Would a line that starts with this key be read back with the same key? */
static bool key_is_writable(const char *key)
{
    size_t length = strlen(key), i;

    if (length == 0 || key[0] == ' ' || key[length - 1] == ' ')
        return false;
    if (key[strspn(key, " \t")] == '#')
        return false; /* a comment */
    for (i = 0; i < length; i++) {
        if (key[i] == '\\') {
            i++;
            if (i == length)
                return false; /* it would protect the "=" */
        } else if (key[i] == '=' || key[i] == '"') {
            return false;
        }
        if (key[i] == '\n')
            return false;
    }
    return true;
}

static bool raw_is_writable(piece raw)
{
    size_t i;

    for (i = 0; i < raw.length; i++) {
        if (raw.text[i] == '\\') {
            i++;
            if (i == raw.length)
                return false; /* it would protect the closing quote */
        } else if (raw.text[i] == '"') {
            return false;
        }
        if (raw.text[i] == '\n' || raw.text[i] == '\0')
            return false;
    }
    return true;
}

static char *put_value(char *to, k2v_kind kind, const piece *items, size_t count)
{
    size_t i;

    if (kind == K2V_ARRAY)
        *to++ = '[';
    for (i = 0; i < count; i++) {
        if (i > 0)
            *to++ = ',';
        *to++ = '"';
        to = put_bytes(to, items[i].text, items[i].length);
        *to++ = '"';
    }
    if (kind == K2V_ARRAY)
        *to++ = ']';
    return to;
}

k2v_status document_put(k2v_doc *doc, const char *key, k2v_kind kind, const piece *items,
                        size_t count)
{
    size_t value_length = kind == K2V_ARRAY ? 2 : 0;
    size_t extra, prefix_length, suffix_length, i;
    const char *prefix, *suffix;
    node *old, *entry;
    char *room;

    for (i = 0; i < count; i++) {
        if (!raw_is_writable(items[i]))
            return K2V_ERR_BAD_TEXT;
        if (kind == K2V_ARRAY && items[i].length == 0)
            return K2V_ERR_EMPTY_ITEM;
        if (!size_add(&value_length, items[i].length) || !size_add(&value_length, i == 0 ? 2 : 3))
            return K2V_ERR_MEMORY;
    }

    old = document_find(doc, key);
    if (old != NULL) {
        prefix = old->text;
        prefix_length = old->value_start;
        suffix = old->text + old->value_start + old->value_length;
        suffix_length = old->length - old->value_start - old->value_length;
    } else {
        if (!key_is_writable(key))
            return K2V_ERR_BAD_KEY;
        if (!index_reserve(&doc->keys, &doc->allocator))
            return K2V_ERR_MEMORY;
        prefix = NULL;
        prefix_length = strlen(key);
        if (!size_add(&prefix_length, 1))
            return K2V_ERR_MEMORY;
        suffix = NULL;
        suffix_length = 0;
    }

    /* Room for the copies of the items (as in load_entry) and for the line. */
    extra = value_length;
    if (!size_add(&extra, value_length) || !size_add(&extra, prefix_length) ||
        !size_add(&extra, suffix_length))
        return K2V_ERR_MEMORY;
    entry = entry_new(&doc->allocator, key, strlen(key), kind, count, extra, &room);
    if (entry == NULL)
        return K2V_ERR_MEMORY;
    for (i = 0; i < count; i++)
        room = entry_put_item(entry, i, items[i], room);

    /* Nothing can fail from here on. */
    entry->text = room;
    if (old != NULL) {
        room = put_bytes(room, prefix, prefix_length);
    } else {
        room = put_bytes(room, key, prefix_length - 1);
        *room++ = '=';
    }
    entry->value_start = prefix_length;
    entry->value_length = value_length;
    room = put_value(room, kind, items, count);
    room = put_bytes(room, suffix, suffix_length);
    entry->length = (size_t)(room - entry->text);

    if (old == NULL) {
        append_change(doc, entry);
        index_insert(&doc->keys, entry);
        return K2V_OK;
    }
    entry->end = old->end;
    entry->line = old->line;
    entry->same_next = old->same_next;
    entry->previous = old->previous;
    entry->next = old->next;
    if (entry->previous != NULL)
        entry->previous->next = entry;
    else
        doc->first = entry;
    if (entry->next != NULL)
        entry->next->previous = entry;
    else
        doc->last = entry;
    index_replace(&doc->keys, old, entry);
    memory_release(&doc->allocator, old);
    return K2V_OK;
}

k2v_status k2v_remove(k2v_doc *doc, const char *key, size_t *removed)
{
    node *entry, *next;
    size_t count = 0;

    if (doc == NULL || key == NULL)
        return K2V_ERR_ARGUMENT;
    entry = document_find(doc, key);
    if (entry == NULL)
        return K2V_ERR_NO_KEY;
    index_remove(&doc->keys, entry);
    for (; entry != NULL; entry = next) {
        next = entry->same_next;
        unlink_node(doc, entry);
        memory_release(&doc->allocator, entry);
        count++;
    }
    doc->line_count -= count;
    doc->lines_moved = true;
    if (removed != NULL)
        *removed = count;
    return K2V_OK;
}

/* Length of the first line of text; *next is the start of the following one or
 * NULL. LF, CR LF and CR end a line; one at the very end starts no new line. */
static size_t text_line(const char *text, const char **next)
{
    size_t length = strcspn(text, "\r\n");
    const char *after = text + length;

    if (*after == '\r' && after[1] == '\n')
        after++;
    *next = *after == '\0' || after[1] == '\0' ? NULL : after + 1;
    return length;
}

k2v_status k2v_add_comment(k2v_doc *doc, const char *text)
{
    const char *line, *next;
    size_t size = 0, lines = 0, length;
    node *run;
    char *room;

    if (doc == NULL || text == NULL)
        return K2V_ERR_ARGUMENT;
    for (line = text; line != NULL; line = next) {
        length = text_line(line, &next);
        lines++;
        if (!size_add(&size, length) || !size_add(&size, 4)) /* "# " and the line ending */
            return K2V_ERR_MEMORY;
    }
    run = run_new(&doc->allocator, size);
    if (run == NULL)
        return K2V_ERR_MEMORY;

    room = (char *)(run + 1);
    run->text = room;
    run->lines = lines;
    for (line = text; line != NULL; line = next) {
        length = text_line(line, &next);
        *room++ = '#';
        if (length > 0)
            *room++ = ' ';
        room = put_bytes(room, line, length);
        if (next != NULL)
            room = put_line_end(room, doc->default_end);
    }
    run->length = (size_t)(room - run->text);
    append_change(doc, run);
    return K2V_OK;
}

/* ---- Writing ---- */

k2v_status k2v_write(const k2v_doc *doc, char **text, size_t *length)
{
    size_t size = 0;
    const node *at;
    bool bom;
    char *made, *to;

    if (text != NULL)
        *text = NULL;
    if (doc == NULL || text == NULL)
        return K2V_ERR_ARGUMENT;
    /* If the first key itself starts with the bytes of a byte order mark, a
     * reader would take them for one unless a real one comes first. */
    bom = doc->has_bom ||
          (doc->first != NULL && starts_with_bom(doc->first->text, doc->first->length));
    if (bom)
        size = BOM_LENGTH;
    for (at = doc->first; at != NULL; at = at->next) {
        if (!size_add(&size, at->length) || !size_add(&size, (size_t)at->end))
            return K2V_ERR_MEMORY;
    }
    made = size == SIZE_MAX ? NULL : memory_new_copy(&doc->allocator, size + 1);
    if (made == NULL)
        return K2V_ERR_MEMORY;

    to = made;
    if (bom)
        to = put_bytes(to, BOM, BOM_LENGTH);
    for (at = doc->first; at != NULL; at = at->next)
        to = put_line_end(put_bytes(to, at->text, at->length), at->end);
    *to = '\0';
    *text = made;
    if (length != NULL)
        *length = size;
    return K2V_OK;
}
