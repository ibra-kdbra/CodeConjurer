#include "find.h"

#include "mem.h"
#include "utf8.h"

#include <string.h>

/* Writes the small letter of the character at `s` and returns its length. */
static size_t fold_one(const char *s, size_t n, char out[4])
{
    uint32_t cp;
    size_t len = utf8_decode(s, n, &cp);

    if (len == 0) {
        out[0] = *s;
        return 1;
    }
    utf8_encode(cp_fold(cp), out);
    return len;
}

bool has_capital(const char *s, size_t n)
{
    size_t i = 0;

    while (i < n) {
        uint32_t cp;
        size_t len = utf8_decode(s + i, n - i, &cp);
        if (len && cp_fold(cp) != cp)
            return true;
        i += len ? len : 1;
    }
    return false;
}

bool finder_set(struct finder *f, const char *s, size_t n, bool any_case)
{
    char *what;
    size_t *back, i, k;

    if (n > SIZE_MAX / 2 / sizeof *back)
        return false;
    what = mem_alloc(n);
    back = mem_alloc(n * sizeof *back);
    if (!what || !back) {
        mem_free(what);
        mem_free(back);
        return false;
    }
    if (n)
        memcpy(what, s, n);
    for (i = 0; any_case && i < n;)
        i += fold_one(s + i, n - i, what + i);
    for (i = 0, k = 0; i < n; i++) {
        if (i) {
            while (k && what[i] != what[k])
                k = back[k - 1];
            k += what[i] == what[k];
        }
        back[i] = k;
    }
    finder_free(f);
    *f = (struct finder){what, n, back, any_case};
    return true;
}

void finder_free(struct finder *f)
{
    mem_free(f->what);
    mem_free(f->back);
    memset(f, 0, sizeof *f);
}

bool finder_next(const struct finder *f, const char *s, size_t n, struct find_place *p,
                 size_t *start)
{
    size_t i = p->at, k = p->fits;

    if (f->len == 0)
        return false;
    while (i < n) {
        char part[4];
        size_t len = 1, j;

        part[0] = s[i];
        if (f->any_case) {
            if ((unsigned char)s[i] >= 0x80)
                len = fold_one(s + i, n - i, part);
            else if (s[i] >= 'A' && s[i] <= 'Z')
                part[0] = (char)(s[i] + 32);
        }
        for (j = 0; j < len; j++) {
            while (k && f->what[k] != part[j])
                k = f->back[k - 1];
            k += f->what[k] == part[j];
            if (k == f->len) {
                *start = i + j + 1 - f->len;
                p->fits = f->back[k - 1];
                p->at = i + len;
                /* A match ends inside a character only if the search text is broken UTF-8. */
                if (j + 1 < len)
                    p->fits = 0;
                return true;
            }
        }
        i += len;
    }
    p->at = i;
    p->fits = k;
    return false;
}

static const char *bytes_of(const struct text *t, size_t line)
{
    const char *s = text_line(t, line)->s;

    return s ? s : "";
}

bool finder_forward(const struct finder *f, const struct text *t, struct pos from,
                    struct pos *found)
{
    size_t line, start;

    if (f->len == 0)
        return false;
    for (line = from.line; line < t->count; line++) {
        struct find_place p = {line == from.line ? from.off : 0, 0};
        if (finder_next(f, bytes_of(t, line), text_len(t, line), &p, &start)) {
            *found = (struct pos){line, start};
            return true;
        }
    }
    return false;
}

bool finder_backward(const struct finder *f, const struct text *t, struct pos from,
                     struct pos *found)
{
    size_t line = from.line + 1, start;

    while (f->len && line-- > 0) {
        struct find_place p = {0, 0};
        bool any = false;
        while (finder_next(f, bytes_of(t, line), text_len(t, line), &p, &start) &&
               (line < from.line || start < from.off)) {
            *found = (struct pos){line, start};
            any = true;
        }
        if (any)
            return true;
    }
    return false;
}

size_t finder_count(const struct finder *f, const struct text *t, struct pos at, size_t *upto)
{
    size_t line, start, count = 0;

    *upto = 0;
    if (f->len == 0)
        return 0;
    for (line = 0; line < t->count; line++) {
        struct find_place p = {0, 0};
        while (finder_next(f, bytes_of(t, line), text_len(t, line), &p, &start)) {
            count++;
            *upto += pos_compare((struct pos){line, start}, at) <= 0;
        }
    }
    return count;
}
