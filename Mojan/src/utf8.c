#include "utf8.h"

#include <string.h>

struct cp_range {
    uint32_t first, last;
};
#include "width_table.h"

/* Characters without a visible form of their own. A file that contains them looks harmless while
 * a compiler or a shell sees something else, so they are always shown as numbers. */
static const struct cp_range hidden_ranges[] = {
    {0x80, 0x9f},     {0xad, 0xad},     {0x61c, 0x61c},     {0x180e, 0x180e},   {0x200b, 0x200b},
    {0x200e, 0x200f}, {0x2028, 0x202e}, {0x2060, 0x206f},   {0xfeff, 0xfeff},   {0xfff9, 0xfffb},
    {0x1d173, 0x1d17a}, {0xe0000, 0xe007f},
};

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static bool in_ranges(const struct cp_range *r, size_t count, uint32_t cp)
{
    size_t low = 0, high = count;

    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (cp > r[mid].last)
            low = mid + 1;
        else if (cp < r[mid].first)
            high = mid;
        else
            return true;
    }
    return false;
}

size_t utf8_decode(const char *s, size_t n, uint32_t *cp)
{
    const unsigned char *u = (const unsigned char *)s;
    uint32_t c;

    if (n == 0)
        return 0;
    if (u[0] < 0x80) {
        *cp = u[0];
        return 1;
    }
    if (u[0] < 0xc2 || u[0] > 0xf4)
        return 0;
    if (n < 2 || (u[1] & 0xc0) != 0x80)
        return 0;
    if (u[0] < 0xe0) {
        *cp = (uint32_t)(u[0] & 0x1f) << 6 | (u[1] & 0x3f);
        return 2;
    }
    if (n < 3 || (u[2] & 0xc0) != 0x80)
        return 0;
    if (u[0] < 0xf0) {
        c = (uint32_t)(u[0] & 0x0f) << 12 | (uint32_t)(u[1] & 0x3f) << 6 | (u[2] & 0x3f);
        if (c < 0x800 || (c >= 0xd800 && c <= 0xdfff))
            return 0;
        *cp = c;
        return 3;
    }
    if (n < 4 || (u[3] & 0xc0) != 0x80)
        return 0;
    c = (uint32_t)(u[0] & 0x07) << 18 | (uint32_t)(u[1] & 0x3f) << 12 |
        (uint32_t)(u[2] & 0x3f) << 6 | (u[3] & 0x3f);
    if (c < 0x10000 || c > 0x10ffff)
        return 0;
    *cp = c;
    return 4;
}

size_t utf8_encode(uint32_t cp, char *out)
{
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xc0 | cp >> 6);
        out[1] = (char)(0x80 | (cp & 0x3f));
        return 2;
    }
    if (cp >= 0xd800 && cp <= 0xdfff)
        return 0;
    if (cp < 0x10000) {
        out[0] = (char)(0xe0 | cp >> 12);
        out[1] = (char)(0x80 | (cp >> 6 & 0x3f));
        out[2] = (char)(0x80 | (cp & 0x3f));
        return 3;
    }
    if (cp > 0x10ffff)
        return 0;
    out[0] = (char)(0xf0 | cp >> 18);
    out[1] = (char)(0x80 | (cp >> 12 & 0x3f));
    out[2] = (char)(0x80 | (cp >> 6 & 0x3f));
    out[3] = (char)(0x80 | (cp & 0x3f));
    return 4;
}

int cp_width(uint32_t cp)
{
    if (cp < 0x20 || cp == 0x7f)
        return -1;
    if (cp < 0x7f)
        return 1;
    if (in_ranges(hidden_ranges, COUNT(hidden_ranges), cp))
        return -1;
    if (cp < 0x300)
        return 1;
    if (in_ranges(zero_ranges, COUNT(zero_ranges), cp))
        return 0;
    return in_ranges(wide_ranges, COUNT(wide_ranges), cp) ? 2 : 1;
}

uint32_t cp_fold(uint32_t c)
{
    bool odd = c & 1;

    if (c < 0x80)
        return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if (c < 0x100)
        return c >= 0xc0 && c <= 0xde && c != 0xd7 ? c + 32 : c;
    if (c < 0x180) {
        if (c == 0x130 || c == 0x131 || c == 0x138 || c == 0x149 || c == 0x17f)
            return c;
        if (c == 0x178)
            return 0xff;
        if ((c > 0x138 && c < 0x149) || c > 0x178)
            return odd ? c + 1 : c;
        return odd ? c : c + 1;
    }
    if (c >= 0x386 && c <= 0x3ab) {
        if (c == 0x386)
            return 0x3ac;
        if (c >= 0x388 && c <= 0x38a)
            return c + 37;
        if (c == 0x38c)
            return 0x3cc;
        if (c == 0x38e || c == 0x38f)
            return c + 63;
        return c >= 0x391 && c != 0x3a2 ? c + 32 : c;
    }
    if (c >= 0x400 && c <= 0x52f) {
        if (c < 0x410)
            return c + 80;
        if (c < 0x430)
            return c + 32;
        if ((c >= 0x460 && c <= 0x481) || (c >= 0x48a && c <= 0x4bf) || c >= 0x4d0)
            return odd ? c : c + 1;
        if (c >= 0x4c1 && c <= 0x4ce)
            return odd ? c + 1 : c;
        return c;
    }
    if (c >= 0x531 && c <= 0x556)
        return c + 48;
    if ((c >= 0x1e00 && c <= 0x1e95) || (c >= 0x1ea0 && c <= 0x1eff))
        return odd ? c : c + 1;
    if (c >= 0xff21 && c <= 0xff3a)
        return c + 32;
    return c;
}

bool cp_is_word(uint32_t cp)
{
    if (cp < 0x80)
        return (cp >= '0' && cp <= '9') || (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
               cp == '_';
    if (cp < 0xc0)
        return cp == 0xaa || cp == 0xb5 || cp == 0xba;
    if (cp == 0xd7 || cp == 0xf7 || (cp >= 0x2000 && cp <= 0x206f) ||
        (cp >= 0x2190 && cp <= 0x2bff) || (cp >= 0x3000 && cp <= 0x303f) ||
        (cp >= 0xff01 && cp <= 0xff0f))
        return false;
    return true;
}

static bool is_mark(uint32_t cp)
{
    return cp >= 0x300 && cp_width(cp) == 0;
}

/* Start of the character or single invalid byte that ends at `off`. A lead byte can never be in
 * the middle of another sequence, so looking back three bytes is enough. */
static size_t unit_prev(const char *s, size_t off)
{
    size_t back;
    uint32_t cp;

    for (back = 1; back <= 4 && back <= off; back++) {
        unsigned char c = (unsigned char)s[off - back];
        if ((c & 0xc0) != 0x80)
            return utf8_decode(s + off - back, back, &cp) == back ? off - back : off - 1;
    }
    return off - 1;
}

struct cluster cluster_at(const char *s, size_t n, size_t off, size_t col, int tab)
{
    unsigned char b = (unsigned char)s[off];
    struct cluster c = {1, 1, CLUSTER_TEXT, b};
    size_t len;
    int width;

    if (b >= 0x20 && b < 0x7f) {
        if (off + 1 >= n || (unsigned char)s[off + 1] < 0x80)
            return c;
    } else if (b < 0x80) {
        if (b == '\t') {
            c.kind = CLUSTER_TAB;
            c.width = tab - (int)(col % (size_t)tab);
        } else {
            c.kind = CLUSTER_CONTROL;
            c.width = 2;
        }
        return c;
    } else {
        len = utf8_decode(s + off, n - off, &c.cp);
        if (len == 0) {
            c.kind = CLUSTER_BYTE;
            c.width = 4;
            return c;
        }
        c.len = len;
        width = cp_width(c.cp);
        if (width <= 0) {
            char label[16];
            c.kind = CLUSTER_CODE;
            cluster_label(&c, label);
            c.width = (int)strlen(label);
            return c;
        }
        c.width = width;
    }
    while (off + c.len < n) {
        uint32_t cp;
        len = utf8_decode(s + off + c.len, n - off - c.len, &cp);
        if (len == 0 || !is_mark(cp))
            break;
        c.len += len;
    }
    return c;
}

/* True if marks that follow the unit at `start` are drawn into it. */
static bool is_base(const char *s, size_t start, size_t end)
{
    uint32_t cp;
    size_t len = utf8_decode(s + start, end - start, &cp);

    return len != 0 && cp_width(cp) > 0;
}

static bool mark_between(const char *s, size_t start, size_t end)
{
    uint32_t cp;

    return utf8_decode(s + start, end - start, &cp) != 0 && is_mark(cp);
}

size_t cluster_prev(const char *s, size_t n, size_t off)
{
    size_t start = unit_prev(s, off), first = start, end = off;

    (void)n;
    while (start > 0 && mark_between(s, start, end)) {
        end = start;
        start = unit_prev(s, start);
    }
    return is_base(s, start, end) ? start : first;
}

size_t cluster_snap(const char *s, size_t n, size_t off)
{
    size_t back, len;
    uint32_t cp;

    if (off >= n)
        return n;
    if (off == 0)
        return 0;
    for (back = 1; back <= 3 && back <= off; back++) {
        if (((unsigned char)s[off - back] & 0xc0) != 0x80) {
            len = utf8_decode(s + off - back, n - off + back, &cp);
            if (len > back)
                off += len - back;
            break;
        }
    }
    if (off >= n)
        return n;
    len = utf8_decode(s + off, n - off, &cp);
    if (len == 0 || !is_mark(cp))
        return off;
    back = cluster_prev(s, n, off);
    if (!is_base(s, back, off))
        return off;
    return back + cluster_at(s, n, back, 0, 8).len;
}

size_t column_of(const char *s, size_t n, size_t off, int tab)
{
    size_t i = 0, col = 0;

    while (i < off) {
        struct cluster c = cluster_at(s, n, i, col, tab);
        i += c.len;
        col += (size_t)c.width;
    }
    return col;
}

size_t offset_of(const char *s, size_t n, size_t col, int tab)
{
    size_t i = 0, at = 0;

    while (i < n) {
        struct cluster c = cluster_at(s, n, i, at, tab);
        if (at + (size_t)c.width > col)
            break;
        i += c.len;
        at += (size_t)c.width;
    }
    return i;
}

void cluster_label(const struct cluster *c, char out[16])
{
    static const char hex[] = "0123456789ABCDEF";
    size_t i = 0;
    int shift;

    switch (c->kind) {
    case CLUSTER_CONTROL:
        out[i++] = '^';
        out[i++] = (char)(c->cp ^ 0x40);
        break;
    case CLUSTER_BYTE:
        out[i++] = '<';
        out[i++] = "0123456789abcdef"[c->cp >> 4 & 15];
        out[i++] = "0123456789abcdef"[c->cp & 15];
        out[i++] = '>';
        break;
    case CLUSTER_CODE:
        out[i++] = '<';
        out[i++] = 'U';
        out[i++] = '+';
        shift = c->cp > 0xfffff ? 20 : c->cp > 0xffff ? 16 : 12;
        for (; shift >= 0; shift -= 4)
            out[i++] = hex[c->cp >> shift & 15];
        out[i++] = '>';
        break;
    case CLUSTER_TEXT:
    case CLUSTER_TAB:
        break;
    }
    out[i] = '\0';
}
