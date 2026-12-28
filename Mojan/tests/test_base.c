/* Characters, text store, search. */
#include "support.h"

#include "find.h"
#include "mem.h"
#include "utf8.h"

#include <stdlib.h>
#include <string.h>

static void test_utf8_round_trip(void)
{
    uint32_t cp, back;
    char s[4];

    for (cp = 0; cp <= 0x110010; cp++) {
        size_t n = utf8_encode(cp, s);
        bool character = cp <= 0x10ffff && !(cp >= 0xd800 && cp <= 0xdfff);
        size_t wanted = !character ? 0 : cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
        if (n != wanted || (n && (utf8_decode(s, n, &back) != n || back != cp ||
                                  (n > 1 && utf8_decode(s, n - 1, &back) != 0)))) {
            CHECK_NUMBER(cp, -1);
            return;
        }
    }
}

static void test_utf8_invalid(void)
{
    static const char *const bad[] = {
        "\x80", "\xbf", "\xc0\x80", "\xc1\xbf", "\xc2", "\xc2!", "\xe0\x80\x80", "\xe0\x9f\xbf",
        "\xed\xa0\x80", "\xed\xbf\xbf", "\xe2\x82", "\xf0\x80\x80\x80", "\xf0\x8f\xbf\xbf",
        "\xf4\x90\x80\x80", "\xf5\x80\x80\x80", "\xf8\x88\x80\x80\x80", "\xfe", "\xff",
    };
    uint32_t cp;
    size_t i;

    for (i = 0; i < sizeof bad / sizeof bad[0]; i++)
        CHECK_NUMBER(utf8_decode(bad[i], strlen(bad[i]), &cp), 0);
    CHECK_NUMBER(utf8_decode("", 0, &cp), 0);
}

static void test_widths(void)
{
    CHECK_NUMBER(cp_width('a'), 1);
    CHECK_NUMBER(cp_width(0xe9), 1);
    CHECK_NUMBER(cp_width(0x301), 0);
    CHECK_NUMBER(cp_width(0x200d), 0);
    CHECK_NUMBER(cp_width(0xfe0f), 0);
    CHECK_NUMBER(cp_width(0x6f22), 2);  /* 漢 */
    CHECK_NUMBER(cp_width(0xac00), 2);  /* 가 */
    CHECK_NUMBER(cp_width(0x1f600), 2); /* grinning face */
    CHECK_NUMBER(cp_width(0xff21), 2);  /* wide A */
    CHECK_NUMBER(cp_width(0xff71), 1);  /* half width katakana */
    CHECK_NUMBER(cp_width(0x2502), 1);  /* box drawing */
    CHECK_NUMBER(cp_width(0x20ac), 1);  /* euro sign */
    CHECK_NUMBER(cp_width(0x20000), 2);
    CHECK_NUMBER(cp_width(0x202e), -1); /* right to left override */
    CHECK_NUMBER(cp_width(0x200b), -1);
    CHECK_NUMBER(cp_width(0x9b), -1);
    CHECK_NUMBER(cp_width(7), -1);
    CHECK_NUMBER(cp_width(0x10ffff), 1);
}

static void check_label(const char *bytes, size_t n, const char *label, int width)
{
    struct cluster c = cluster_at(bytes, n, 0, 0, 4);
    char out[16];

    cluster_label(&c, out);
    CHECK_STRING(out, label);
    CHECK_NUMBER(c.width, width);
}

static void test_labels(void)
{
    check_label("\x01", 1, "^A", 2);
    check_label("\0", 1, "^@", 2);
    check_label("\x7f", 1, "^?", 2);
    check_label("\x1b", 1, "^[", 2);
    check_label("\xff", 1, "<ff>", 4);
    check_label("\xc2\x9b", 2, "<U+009B>", 8);
    check_label("\xe2\x80\xae", 3, "<U+202E>", 8);
    check_label("\xcc\x81", 2, "<U+0301>", 8);         /* a mark without a character */
    check_label("\xf3\xa0\x80\xa0", 4, "<U+E0020>", 9);
}

static void test_fold(void)
{
    static const char *const pairs[] = {"A", "a", "Z", "z", "Ä", "ä", "Þ", "þ", "Ÿ", "ÿ", "Č", "č",
                                        "Ł", "ł", "Ž", "ž", "Σ", "σ", "Ά", "ά", "Ω", "ω", "Ж", "ж",
                                        "Ё", "ё", "Ґ", "ґ", "Ա", "ա", "Ế", "ế", "Ａ", "ａ"};
    uint32_t cp, a, b;
    char s[4], t[4];
    size_t i;

    for (i = 0; i < sizeof pairs / sizeof pairs[0]; i += 2) {
        utf8_decode(pairs[i], strlen(pairs[i]), &a);
        utf8_decode(pairs[i + 1], strlen(pairs[i + 1]), &b);
        CHECK_NUMBER(cp_fold(a), b);
        CHECK_NUMBER(cp_fold(b), b);
    }
    for (cp = 0; cp < 0x11000; cp++) {
        uint32_t low = cp_fold(cp);
        if (low == cp)
            continue;
        CHECK_NUMBER(cp_fold(low), low);
        CHECK_NUMBER(utf8_encode(low, t), utf8_encode(cp, s));
    }
    CHECK_NUMBER(cp_fold(0xd7), 0xd7); /* multiplication sign */
}

/* Pieces that lines are made of in the random tests. */
static const char *const pieces[] = {"a", "b", " ", "\t", "é", "漢", "\xcc\x81", "\xff", "\xe2\x82",
                                     "\x01", "\r", "😀", "\xe2\x80\x8d", "\xe2\x80\xae", "A", "É"};
#define PIECES (sizeof pieces / sizeof pieces[0])

static size_t random_line(struct random *r, char *out, size_t count)
{
    size_t n = 0;

    while (count-- > 0) {
        const char *p = pieces[random_below(r, PIECES)];
        memcpy(out + n, p, strlen(p));
        n += strlen(p);
    }
    return n;
}

static void test_clusters(void)
{
    struct random r = {1};
    int round;

    for (round = 0; round < 20000; round++) {
        char s[200];
        size_t n = random_line(&r, s, random_below(&r, 20)), i, last = 0, col = 0;
        bool start[200] = {false};
        for (i = 0; i < n;) {
            struct cluster c = cluster_at(s, n, i, col, 4);
            start[i] = true;
            if (i)
                CHECK_NUMBER(cluster_prev(s, n, i), last);
            CHECK_NUMBER(column_of(s, n, i, 4), col);
            CHECK_NUMBER(offset_of(s, n, col, 4), i);
            CHECK_NUMBER(offset_of(s, n, col + (size_t)c.width - 1, 4), i);
            CHECK(c.len > 0 && c.width > 0);
            last = i;
            i += c.len;
            col += (size_t)c.width;
        }
        CHECK_NUMBER(i, n);
        if (n)
            CHECK_NUMBER(cluster_prev(s, n, n), last);
        for (i = n, last = n; i-- > 0;) {
            CHECK_NUMBER(cluster_snap(s, n, i), start[i] ? i : last);
            if (start[i])
                last = i;
        }
        if (failures)
            return;
    }
}

/* The store against one flat piece of memory. */
static void test_store(void)
{
    struct random r = {2};
    struct text t;
    char *flat = malloc(1 << 16), *copy = malloc(1 << 16);
    size_t n = 0;
    int round;

    CHECK(text_init(&t));
    for (round = 0; round < 60000 && !failures; round++) {
        size_t from = random_below(&r, n + 1), to = from + random_below(&r, 12), at, i, line, off;
        char ins[64];
        size_t len = random_below(&r, 10), k;
        struct pos a = {0, 0}, b = {0, 0};
        if (to > n || random_below(&r, 3) == 0)
            to = from;
        if (random_below(&r, 200) == 0) {
            from = 0;
            to = n;
        }
        for (i = 0; i < len; i++)
            ins[i] = "ab\n\r\n"[random_below(&r, 5)];
        for (i = 0, line = 0, off = 0; i <= n; i++) {
            if (i == from)
                a = (struct pos){line, off};
            if (i == to)
                b = (struct pos){line, off};
            off++;
            if (i < n && flat[i] == '\n') {
                line++;
                off = 0;
            }
        }
        /* The store never cuts between CR and LF, but it has to survive it. */
        CHECK_NUMBER(text_span(&t, a, b), to - from);
        text_copy(&t, a, b, copy);
        CHECK_BYTES(copy, to - from, flat + from, to - from);
        CHECK(text_replace(&t, a, b, ins, len));
        memmove(flat + from + len, flat + to, n - to);
        memcpy(flat + from, ins, len);
        n = n - (to - from) + len;
        CHECK_NUMBER(t.bytes, n);
        for (i = 0, at = 0; i < t.count; i++) {
            const struct line *l = text_line(&t, i);
            CHECK(at + l->len <= n);
            if (at + l->len > n)
                break;
            if (l->len)
                CHECK_BYTES(l->s, l->len, flat + at, l->len);
            for (k = 0; k + 1 < l->len; k++)
                CHECK(l->s[k] != '\n');
            CHECK((i + 1 < t.count) == (l->len > 0 && l->s[l->len - 1] == '\n'));
            at += l->len;
        }
        CHECK_NUMBER(at, n);
        if (n > 300)
            n -= 0;
    }
    text_free(&t);
    free(flat);
    free(copy);
}

/* All matches, found in the simplest way. */
static size_t slow_matches(const char *what, size_t w, const char *s, size_t n, bool any_case,
                           size_t *out)
{
    size_t count = 0, i, k;

    for (i = 0; w && i + w <= n; i++) {
        for (k = 0; k < w; k++) {
            char a = what[k], b = s[i + k];
            if (any_case && a >= 'A' && a <= 'Z')
                a = (char)(a + 32);
            if (any_case && b >= 'A' && b <= 'Z')
                b = (char)(b + 32);
            if (a != b)
                break;
        }
        if (k == w)
            out[count++] = i;
    }
    return count;
}

static void test_find(void)
{
    struct random r = {3};
    struct finder f;
    int round;

    memset(&f, 0, sizeof f);
    for (round = 0; round < 100000 && !failures; round++) {
        char s[40], what[6];
        size_t n = random_below(&r, sizeof s), w = random_below(&r, sizeof what), i, start;
        size_t wanted[40], count, got = 0;
        struct find_place p = {0, 0};
        bool any_case = random_below(&r, 2);
        for (i = 0; i < n; i++)
            s[i] = "aabA\0"[random_below(&r, 5)];
        for (i = 0; i < w; i++)
            what[i] = "aabA\0"[random_below(&r, 5)];
        CHECK(finder_set(&f, what, w, any_case));
        count = slow_matches(what, w, s, n, any_case, wanted);
        while (finder_next(&f, s, n, &p, &start)) {
            CHECK(got < count && wanted[got] == start);
            got++;
        }
        CHECK_NUMBER(got, count);
    }
    finder_free(&f);
}

static void test_find_cases(void)
{
    struct finder f;
    struct find_place p = {0, 0};
    size_t start = 0;
    const char *line = "Übung ÜBUNG übung";

    memset(&f, 0, sizeof f);
    CHECK(finder_set(&f, "übung", 6, true));
    CHECK(finder_next(&f, line, strlen(line), &p, &start) && start == 0);
    CHECK(finder_next(&f, line, strlen(line), &p, &start) && start == 7);
    CHECK(finder_next(&f, line, strlen(line), &p, &start) && start == 14);
    CHECK(!finder_next(&f, line, strlen(line), &p, &start));
    CHECK(has_capital("aÜ", 3));
    CHECK(!has_capital("aü1 \xff", 6));
    finder_free(&f);
}

/* A search text that nearly fits everywhere must not take quadratic time: 4 MB times 200 kB steps
 * would not end within the time limit of the test. */
static void test_find_long(void)
{
    size_t n = 4 << 20, w = 200000, start, count = 0;
    char *s = malloc(n), *what = malloc(w);
    struct finder f;
    struct find_place p = {0, 0};

    memset(s, 'a', n);
    memset(what, 'a', w);
    memset(&f, 0, sizeof f);
    CHECK(finder_set(&f, what, w, true));
    while (finder_next(&f, s, n, &p, &start))
        count++;
    CHECK_NUMBER(count, n - w + 1);
    what[w / 2] = 'b';
    CHECK(finder_set(&f, what, w, true));
    p = (struct find_place){0, 0};
    CHECK(!finder_next(&f, s, n, &p, &start));
    finder_free(&f);
    free(s);
    free(what);
}

int main(void)
{
    test_utf8_round_trip();
    test_utf8_invalid();
    test_widths();
    test_labels();
    test_fold();
    test_clusters();
    test_store();
    test_find();
    test_find_cases();
    test_find_long();
    return finish("base");
}
