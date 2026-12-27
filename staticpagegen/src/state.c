#include "platform.h"

#include "state.h"
#include "text.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define FIRST_LINE PROGRAM_NAME "-state 1\n"

static const char *const tree_names[KIND_COUNT] = {"web", "gopher"};

/* ---- Tree ---- */

struct node *node_new(struct node *parent, const char *name, size_t length)
{
    struct node *node = mem_new(sizeof *node);

    node->name = mem_copy(name, length);
    node->parent = parent;
    return node;
}

void node_free(struct node *top)
{
    struct node *node = top;

    while (node != NULL) {
        struct node *parent = node->parent;

        if (node->child_count > 0) {
            node = node->children[--node->child_count];
            continue;
        }
        free(node->children);
        free(node->temporary);
        free(node->name);
        free(node);
        node = node == top ? NULL : parent;
    }
}

struct node *node_skip(const struct node *node, const struct node *top)
{
    while (node != top) {
        const struct node *parent = node->parent;

        if (node->index + 1 < parent->child_count)
            return parent->children[node->index + 1];
        node = parent;
    }
    return NULL;
}

struct node *node_next(const struct node *node, const struct node *top)
{
    return node->child_count > 0 ? node->children[0] : node_skip(node, top);
}

struct node *node_deepest(struct node *top)
{
    while (top->child_count > 0)
        top = top->children[0];
    return top;
}

struct node *node_next_up(const struct node *node, const struct node *top)
{
    if (node == top)
        return NULL;
    if (node->index + 1 < node->parent->child_count)
        return node_deepest(node->parent->children[node->index + 1]);
    return node->parent;
}

/* ---- Writing ---- */

static void add_time(struct buf *out, int64_t seconds, int32_t nanoseconds)
{
    buf_byte(out, ',');
    buf_num(out, seconds);
    buf_byte(out, '.');
    buf_num(out, nanoseconds);
}

static void add_stamp(struct buf *out, const struct stamp *stamp)
{
    buf_unum(out, stamp->ino);
    buf_byte(out, ',');
    buf_num(out, stamp->size);
    add_time(out, stamp->modified, stamp->modified_ns);
    add_time(out, stamp->changed, stamp->changed_ns);
}

static void add_name(struct buf *out, const struct node *node)
{
    buf_byte(out, ' ');
    text_add_url(out, node->name, strlen(node->name));
    buf_byte(out, '\n');
}

static void add_doubtful(struct buf *out, const struct node *node, enum thing thing, const struct stamp *stamp)
{
    buf_str(out, thing == DIRECTORY ? "?d " : thing == COPY ? "?f " : "?p ");
    if (thing == DIRECTORY)
        buf_unum(out, stamp->ino);
    else
        add_stamp(out, stamp);
    add_name(out, node);
}

static void add_node(struct buf *out, const struct node *node)
{
    if (node->doubtful) {
        if (node->have != NOTHING)
            add_doubtful(out, node, node->have, &node->have_stamp);
        /* If a directory gives way, its content has to be listed before the thing that follows. */
        if (node->next != NOTHING && node->have != DIRECTORY)
            add_doubtful(out, node, node->next, &node->next_stamp);
    } else if (node->have == DIRECTORY) {
        buf_byte(out, 'd');
        add_name(out, node);
    } else if (node->have == PAGE) {
        buf_str(out, "p ");
        add_stamp(out, &node->have_stamp);
        add_name(out, node);
    } else if (node->have == COPY) {
        buf_str(out, node->binary ? "f b" : "f t");
        buf_str(out, node->recent ? " r " : " s ");
        add_stamp(out, &node->have_stamp);
        buf_byte(out, ' ');
        if (node->source_known)
            add_stamp(out, &node->source_stamp);
        else
            buf_byte(out, '-');
        add_name(out, node);
    }
}

static bool is_directory(const struct node *node)
{
    return node->have == DIRECTORY || node->next == DIRECTORY;
}

static void end_node(struct buf *out, const struct node *node)
{
    if (!is_directory(node))
        return;
    buf_str(out, "u\n");
    if (node->doubtful && node->have == DIRECTORY && node->next != NOTHING)
        add_doubtful(out, node, node->next, &node->next_stamp);
}

static void add_tree(struct buf *out, const struct node *root)
{
    const struct node *node = root;

    for (;;) {
        if ((node == root || is_directory(node)) && node->child_count > 0) {
            node = node->children[0];
            add_node(out, node);
            continue;
        }
        while (node != root) {
            const struct node *parent = node->parent;

            end_node(out, node);
            if (node->index + 1 < parent->child_count) {
                node = parent->children[node->index + 1];
                add_node(out, node);
                break;
            }
            node = parent;
        }
        if (node == root)
            return;
    }
}

/* The last line: how many lines there are before it, and their checksum. */
static void add_last_line(struct buf *out, const char *text, size_t length)
{
    static const char hex[] = "0123456789abcdef";
    const uint32_t checksum = text_checksum(text, length);
    unsigned long long lines = 0;
    size_t i;
    int shift;

    for (i = 0; i < length; i++)
        if (text[i] == '\n')
            lines++;
    buf_str(out, "end ");
    buf_unum(out, lines);
    buf_byte(out, ' ');
    for (shift = 28; shift >= 0; shift -= 4)
        buf_byte(out, hex[checksum >> shift & 15U]);
    buf_byte(out, '\n');
}

void state_write(const struct state *s, struct buf *out)
{
    struct buf last = {0};
    int kind;

    buf_str(out, FIRST_LINE);
    if (s->token[0] != '\0') {
        buf_str(out, "unfinished ");
        buf_str(out, s->token);
        buf_byte(out, '\n');
    }
    for (kind = 0; kind < KIND_COUNT; kind++) {
        if (s->trees[kind] == NULL)
            continue;
        buf_str(out, "tree ");
        buf_str(out, tree_names[kind]);
        buf_byte(out, '\n');
        add_tree(out, s->trees[kind]);
    }
    add_last_line(&last, out->data, out->len);
    buf_add(out, last.data, last.len);
    buf_free(&last);
}

/* ---- Reading ---- */

struct field {
    const char *text;
    size_t length;
};

#define MAX_FIELDS 6

/* Splits a line at single spaces. Returns 0 if there are too many fields or an empty one. */
static size_t split(const char *line, size_t length, struct field *fields)
{
    size_t count = 0, start = 0, i;

    for (i = 0; i <= length; i++) {
        if (i < length && line[i] != ' ')
            continue;
        if (count == MAX_FIELDS || i == start)
            return 0;
        fields[count].text = line + start;
        fields[count].length = i - start;
        count++;
        start = i + 1;
    }
    return count;
}

static bool is_word(const struct field *field, const char *word)
{
    return field->length == strlen(word) && memcmp(field->text, word, field->length) == 0;
}

/* Reads digits up to `stop` or to the end. No sign, no leading zero, no overflow. */
static bool take_digits(const char **at, const char *end, uint64_t limit, uint64_t *value)
{
    const char *p = *at;

    *value = 0;
    if (p == end || *p < '0' || *p > '9' || (*p == '0' && end - p > 1 && p[1] >= '0' && p[1] <= '9'))
        return false;
    for (; p < end && *p >= '0' && *p <= '9'; p++) {
        const uint64_t digit = (uint64_t)(*p - '0');

        if (*value > (limit - digit) / 10)
            return false;
        *value = *value * 10 + digit;
    }
    *at = p;
    return true;
}

static bool take_char(const char **at, const char *end, char c)
{
    if (*at == end || **at != c)
        return false;
    ++*at;
    return true;
}

static bool take_time(const char **at, const char *end, int64_t *seconds, int32_t *nanoseconds)
{
    const bool negative = *at < end && **at == '-';
    uint64_t value;

    if (negative)
        ++*at;
    if (!take_digits(at, end, INT64_MAX, &value) || (negative && value == 0))
        return false;
    *seconds = negative ? -(int64_t)value : (int64_t)value;
    if (!take_char(at, end, '.') || !take_digits(at, end, 999999999, &value))
        return false;
    *nanoseconds = (int32_t)value;
    return true;
}

static bool read_stamp(const struct field *field, struct stamp *stamp)
{
    const char *at = field->text, *end = at + field->length;
    uint64_t size;

    if (!take_digits(&at, end, UINT64_MAX, &stamp->ino) || !take_char(&at, end, ',') ||
        !take_digits(&at, end, INT64_MAX, &size) || !take_char(&at, end, ','))
        return false;
    stamp->size = (int64_t)size;
    return take_time(&at, end, &stamp->modified, &stamp->modified_ns) && take_char(&at, end, ',') &&
           take_time(&at, end, &stamp->changed, &stamp->changed_ns) && at == end;
}

struct reader {
    struct state *state;
    struct node *dir; /* the directory the next line belongs to; NULL before the first tree */
    size_t *capacities; /* of the lists of `dir` and the directories above it */
    size_t depth, depth_capacity;
    struct buf name;
};

static bool read_name(struct reader *r, const struct field *field)
{
    const struct buf *name = &r->name;

    buf_clear(&r->name);
    return text_decode_url(&r->name, field->text, field->length) && name->len > 0 &&
           memchr(name->data, '\0', name->len) == NULL && memchr(name->data, '/', name->len) == NULL &&
           strcmp(name->data, ".") != 0 && strcmp(name->data, "..") != 0;
}

/* Returns the node for the name that was read last, or NULL if the name is out of order. */
static struct node *add_child(struct reader *r, bool doubtful)
{
    struct node *dir = r->dir, *node;
    size_t *capacity = &r->capacities[r->depth];

    if (dir->child_count > 0) {
        struct node *last = dir->children[dir->child_count - 1];
        const int order = strcmp(last->name, r->name.data);

        if (order == 0 && doubtful && last->doubtful && last->next == NOTHING)
            return last;
        if (order >= 0)
            return NULL;
    }
    dir->children = mem_grow(dir->children, dir->child_count, capacity, sizeof(struct node *));
    node = node_new(dir, r->name.data, r->name.len);
    node->index = dir->child_count;
    node->doubtful = doubtful;
    dir->children[dir->child_count++] = node;
    return node;
}

static void enter(struct reader *r, struct node *node)
{
    r->dir = node;
    r->capacities = mem_grow(r->capacities, r->depth + 1, &r->depth_capacity, sizeof *r->capacities);
    r->capacities[++r->depth] = 0;
}

static bool read_line(struct reader *r, const char *line, size_t length)
{
    struct field fields[MAX_FIELDS];
    const size_t count = split(line, length, fields);
    struct node *node;
    int kind;

    if (count == 0)
        return false;
    if (count == 2 && is_word(&fields[0], "tree")) {
        for (kind = 0; kind < KIND_COUNT; kind++) {
            if (!is_word(&fields[1], tree_names[kind]))
                continue;
            if (r->state->trees[kind] != NULL || r->depth != 0)
                return false;
            r->state->trees[kind] = node_new(NULL, "", 0);
            r->state->trees[kind]->have = DIRECTORY;
            r->dir = r->state->trees[kind];
            r->capacities = mem_grow(r->capacities, 0, &r->depth_capacity, sizeof *r->capacities);
            r->capacities[0] = 0;
            return true;
        }
        return false;
    }
    if (r->dir == NULL)
        return false;
    if (count == 1 && is_word(&fields[0], "u")) {
        if (r->depth == 0)
            return false;
        r->dir = r->dir->parent;
        r->depth--;
        return true;
    }
    if (!read_name(r, &fields[count - 1]))
        return false;
    if (count == 2 && is_word(&fields[0], "d")) {
        node = add_child(r, false);
        if (node == NULL)
            return false;
        node->have = DIRECTORY;
        enter(r, node);
        return true;
    }
    if (count == 3 && is_word(&fields[0], "p")) {
        node = add_child(r, false);
        if (node == NULL)
            return false;
        node->have = PAGE;
        return read_stamp(&fields[1], &node->have_stamp);
    }
    if (count == 6 && is_word(&fields[0], "f")) {
        node = add_child(r, false);
        if (node == NULL)
            return false;
        node->have = COPY;
        node->binary = is_word(&fields[1], "b");
        node->recent = is_word(&fields[2], "r");
        node->source_known = !is_word(&fields[4], "-");
        return (node->binary || is_word(&fields[1], "t")) && (node->recent || is_word(&fields[2], "s")) &&
               read_stamp(&fields[3], &node->have_stamp) &&
               (!node->source_known || read_stamp(&fields[4], &node->source_stamp));
    }
    if (count == 3 && fields[0].length == 2 && fields[0].text[0] == '?') {
        const char sign = fields[0].text[1];
        const enum thing thing = sign == 'd' ? DIRECTORY : sign == 'f' ? COPY : sign == 'p' ? PAGE : NOTHING;
        struct stamp stamp;

        memset(&stamp, 0, sizeof stamp);
        if (thing == NOTHING)
            return false;
        if (thing == DIRECTORY) {
            const char *at = fields[1].text, *end = at + fields[1].length;

            if (!take_digits(&at, end, UINT64_MAX, &stamp.ino) || at != end)
                return false;
        } else if (!read_stamp(&fields[1], &stamp)) {
            return false;
        }
        node = add_child(r, true);
        if (node == NULL || (node->have == DIRECTORY && thing == DIRECTORY))
            return false;
        if (node->have == NOTHING) {
            node->have = thing;
            node->have_stamp = stamp;
        } else {
            node->next = thing;
            node->next_stamp = stamp;
        }
        if (thing == DIRECTORY)
            enter(r, node);
        return true;
    }
    return false;
}

static const char *parse(struct reader *r, const char *text, size_t length)
{
    static const char damaged[] = "it is damaged";
    const size_t first = strlen(FIRST_LINE);
    const size_t version_at = strlen(PROGRAM_NAME "-state ");
    size_t at, end;
    struct field fields[MAX_FIELDS];
    struct buf last = {0};
    bool intact;

    if (length < version_at || memcmp(text, FIRST_LINE, version_at) != 0)
        return damaged;
    if (length < first || memcmp(text, FIRST_LINE, first) != 0)
        return memchr(text, '\n', length) != NULL ? "its version is not known" : damaged;
    if (text[length - 1] != '\n')
        return damaged;

    /* The last line covers all others, so nothing is looked at unless the text is complete. */
    end = length - 1;
    while (end > 0 && text[end - 1] != '\n')
        end--;
    add_last_line(&last, text, end);
    intact = last.len == length - end && memcmp(last.data, text + end, last.len) == 0;
    buf_free(&last);
    if (!intact)
        return damaged;

    for (at = first; at < end;) {
        const char *line = text + at;
        const size_t size = (size_t)((const char *)memchr(line, '\n', end - at) - line);

        if (at == first && split(line, size, fields) == 2 && is_word(&fields[0], "unfinished")) {
            size_t i;

            if (fields[1].length != TOKEN_LENGTH)
                return damaged;
            for (i = 0; i < TOKEN_LENGTH; i++) {
                const char c = fields[1].text[i];

                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
                    return damaged;
                r->state->token[i] = c;
            }
        } else if (!read_line(r, line, size)) {
            return damaged;
        }
        at += size + 1;
    }
    return r->depth == 0 ? NULL : damaged;
}

const char *state_parse(struct state *s, const char *text, size_t length)
{
    struct reader r;
    const char *reason;

    memset(&r, 0, sizeof r);
    memset(s, 0, sizeof *s);
    r.state = s;
    reason = parse(&r, text, length);
    free(r.capacities);
    buf_free(&r.name);
    if (reason != NULL)
        state_free(s);
    return reason;
}

void state_free(struct state *s)
{
    int kind;

    for (kind = 0; kind < KIND_COUNT; kind++)
        node_free(s->trees[kind]);
    memset(s, 0, sizeof *s);
}
