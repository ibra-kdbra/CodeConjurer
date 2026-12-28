#include "text.h"

#include "mem.h"

#include <string.h>

static size_t slot(const struct text *t, size_t i)
{
    return i < t->gap ? i : i + (t->room - t->count);
}

struct line *text_line(const struct text *t, size_t i)
{
    return &t->v[slot(t, i)];
}

size_t text_len(const struct text *t, size_t i)
{
    const struct line *l = text_line(t, i);

    if (i + 1 == t->count)
        return l->len;
    if (l->len >= 2 && l->s[l->len - 2] == '\r')
        return l->len - 2;
    return l->len - 1;
}

struct pos text_end(const struct text *t)
{
    return (struct pos){t->count - 1, text_len(t, t->count - 1)};
}

bool text_init(struct text *t)
{
    memset(t, 0, sizeof *t);
    if (!mem_reserve(&t->v, &t->room, 1, sizeof *t->v))
        return false;
    t->v[0] = (struct line){NULL, 0, 0, 0};
    t->count = t->gap = 1;
    return true;
}

bool text_adopt(struct text *t, char *block, size_t n)
{
    size_t lines = 1, i;
    const char *p, *end = block + n;
    struct line *v;

    for (p = block; p < end && (p = memchr(p, '\n', (size_t)(end - p))) != NULL; p++)
        lines++;
    if (lines > SIZE_MAX / 2 / sizeof *v)
        return false;
    v = mem_alloc(lines * sizeof *v);
    if (!v)
        return false;
    for (i = 0, p = block; i < lines; i++) {
        const char *stop = p < end ? memchr(p, '\n', (size_t)(end - p)) : NULL;
        size_t len = stop ? (size_t)(stop - p) + 1 : (size_t)(end - p);
        v[i] = (struct line){(char *)(uintptr_t)p, len, 0, i ? STATE_UNKNOWN : 0};
        p += len;
    }
    *t = (struct text){v, lines, lines, lines, block, n};
    return true;
}

static void line_drop(struct line *l)
{
    if (l->room)
        mem_free(l->s);
}

void text_free(struct text *t)
{
    size_t i;

    for (i = 0; i < t->count; i++)
        line_drop(text_line(t, i));
    mem_free(t->v);
    mem_free(t->block);
    memset(t, 0, sizeof *t);
}

int pos_compare(struct pos a, struct pos b)
{
    if (a.line != b.line)
        return a.line < b.line ? -1 : 1;
    return a.off < b.off ? -1 : a.off > b.off;
}

struct pos pos_after(struct pos p, const char *s, size_t n)
{
    const char *end, *next;

    if (n == 0)
        return p;
    end = s + n;
    while (s < end && (next = memchr(s, '\n', (size_t)(end - s))) != NULL) {
        p.line++;
        p.off = 0;
        s = next + 1;
    }
    p.off += (size_t)(end - s);
    return p;
}

size_t text_span(const struct text *t, struct pos a, struct pos b)
{
    size_t n, i;

    if (a.line == b.line)
        return b.off - a.off;
    n = text_line(t, a.line)->len - a.off + b.off;
    for (i = a.line + 1; i < b.line; i++)
        n += text_line(t, i)->len;
    return n;
}

void text_copy(const struct text *t, struct pos a, struct pos b, char *out)
{
    size_t i;

    for (i = a.line; i <= b.line; i++) {
        const struct line *l = text_line(t, i);
        size_t from = i == a.line ? a.off : 0, to = i == b.line ? b.off : l->len;
        if (to > from) {
            memcpy(out, l->s + from, to - from);
            out += to - from;
        }
    }
}

static void move_gap(struct text *t, size_t to)
{
    size_t hole = t->room - t->count;

    if (to < t->gap)
        memmove(t->v + to + hole, t->v + to, (t->gap - to) * sizeof *t->v);
    else if (to > t->gap)
        memmove(t->v + t->gap, t->v + t->gap + hole, (to - t->gap) * sizeof *t->v);
    t->gap = to;
}

/* Room for `more` lines in the gap. */
static bool widen_gap(struct text *t, size_t more)
{
    size_t behind = t->count - t->gap, old = t->room;

    if (t->room - t->count >= more)
        return true;
    if (!mem_reserve(&t->v, &t->room, t->count + more, sizeof *t->v))
        return false;
    memmove(t->v + t->room - behind, t->v + old - behind, behind * sizeof *t->v);
    return true;
}

static bool line_edit(struct line *l, size_t from, size_t to, const char *s, size_t n)
{
    size_t len = l->len - (to - from) + n;

    if (!l->room) {
        size_t room = len + len / 8 + 16;
        char *own = mem_alloc(room);
        if (!own)
            return false;
        if (from)
            memcpy(own, l->s, from);
        if (n)
            memcpy(own + from, s, n);
        if (l->len > to)
            memcpy(own + from + n, l->s + to, l->len - to);
        l->s = own;
        l->room = room;
    } else {
        if (!mem_reserve(&l->s, &l->room, len, 1))
            return false;
        memmove(l->s + from + n, l->s + to, l->len - to);
        if (n)
            memcpy(l->s + from, s, n);
    }
    l->len = len;
    return true;
}

static bool line_make(struct line *l, const char *a, size_t na, const char *b, size_t nb)
{
    size_t len = na + nb;

    *l = (struct line){NULL, len, len, STATE_UNKNOWN};
    if (len == 0)
        return true;
    l->s = mem_alloc(len);
    if (!l->s)
        return false;
    if (na)
        memcpy(l->s, a, na);
    if (nb)
        memcpy(l->s + na, b, nb);
    return true;
}

bool text_replace(struct text *t, struct pos a, struct pos b, const char *s, size_t n)
{
    size_t removed = b.line - a.line + 1, added = 1, i, made = 0, gone;
    const char *p, *end, *rest;
    struct line *first = text_line(t, a.line), *last = text_line(t, b.line), *fresh;
    uint32_t state = first->state;

    if (n == 0)
        s = "";
    end = s + n;
    for (p = s; p < end && (p = memchr(p, '\n', (size_t)(end - p))) != NULL; p++)
        added++;
    if (added == 1 && removed == 1) {
        if (!line_edit(first, a.off, b.off, s, n))
            return false;
        t->bytes = t->bytes - (b.off - a.off) + n;
        return true;
    }
    gone = text_span(t, a, b);
    if (added > SIZE_MAX / 2 / sizeof *fresh)
        return false;
    fresh = mem_alloc(added * sizeof *fresh);
    if (!fresh)
        return false;
    rest = last->s ? last->s + b.off : NULL;
    p = s;
    for (made = 0; made < added; made++) {
        const char *mark = made + 1 < added ? memchr(p, '\n', (size_t)(end - p)) : NULL;
        const char *stop = mark ? mark + 1 : end;
        const char *head = made == 0 ? first->s : p;
        size_t nhead = made == 0 ? a.off : (size_t)(stop - p);
        const char *tail = made == 0 ? p : rest;
        size_t ntail = made == 0 ? (size_t)(stop - p) : made + 1 == added ? last->len - b.off : 0;
        bool ok;

        if (added == 1) {
            /* Lines are joined: head, new bytes and rest make one line. */
            ok = line_make(&fresh[0], head, nhead, p, n) &&
                 line_edit(&fresh[0], nhead + n, nhead + n, rest, last->len - b.off);
            if (!ok && fresh[0].room)
                mem_free(fresh[0].s);
        } else {
            ok = line_make(&fresh[made], head, nhead, tail, ntail);
        }
        if (!ok)
            break;
        p = stop;
    }
    if (made < added || !widen_gap(t, added > removed ? added - removed : 0)) {
        for (i = 0; i < made; i++)
            line_drop(&fresh[i]);
        mem_free(fresh);
        return false;
    }
    /* From here on nothing can fail. */
    move_gap(t, a.line);
    for (i = 0; i < removed; i++)
        line_drop(text_line(t, a.line + i));
    t->count -= removed;
    memcpy(t->v + t->gap, fresh, added * sizeof *fresh);
    t->v[t->gap].state = state;
    t->gap += added;
    t->count += added;
    t->bytes = t->bytes - gone + n;
    mem_free(fresh);
    return true;
}
