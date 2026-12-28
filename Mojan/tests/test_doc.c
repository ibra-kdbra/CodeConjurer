/* Editing, undo, and a long run of random changes against a slow and simple model. */
#include "support.h"

#include "mem.h"
#include "utf8.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- examples -------------------------------------------------------------------------------- */

#define ROUND_TRIP(before, after)                                                                  \
    do {                                                                                           \
        struct doc d;                                                                              \
        CHECK(doc_init(&d));                                                                       \
        load_doc(&d, before, sizeof(before) - 1);                                                  \
        CHECK_TEXT(&d, before);                                                                    \
        CHECK(!doc_changed(&d));                                                                   \
        CHECK_NUMBER(doc_type(&d, 'x'), DID);                                                      \
        CHECK_TEXT(&d, after);                                                                     \
        CHECK(doc_changed(&d));                                                                    \
        CHECK_NUMBER(doc_undo(&d), DID);                                                           \
        CHECK_TEXT(&d, before);                                                                    \
        CHECK(!doc_changed(&d));                                                                   \
        CHECK_NUMBER(doc_redo(&d), DID);                                                           \
        CHECK_TEXT(&d, after);                                                                     \
        doc_free(&d);                                                                              \
    } while (0)

static void test_line_ends(void)
{
    ROUND_TRIP("a\r\nb\r\n", "xa\r\nb\r\n");
    ROUND_TRIP("a\nb", "xa\nb");
    ROUND_TRIP("a\r\nb\nc\n", "xa\r\nb\nc\n");
    ROUND_TRIP("", "x\n");
    ROUND_TRIP("\xff\x00z\n", "x\xff\x00z\n");
    ROUND_TRIP("\n\n", "x\n\n");
    ROUND_TRIP("\n", "x\n");
    ROUND_TRIP("\r\n", "x\r\n");
    ROUND_TRIP("a\r", "xa\r");
    ROUND_TRIP("a\rb\n", "xa\rb\n");
    ROUND_TRIP("\xef\xbb\xbf" "a\n", "\xef\xbb\xbf" "xa\n");
    ROUND_TRIP("\xef\xbb\xbf", "\xef\xbb\xbf" "x\n");
    ROUND_TRIP("a\n\xef\xbb\xbf" "b", "xa\n\xef\xbb\xbf" "b");
}

#define START(text) start_editor(text, sizeof(text) - 1, NULL)

/* Text, language, keys, text afterwards. */
#define KEYS(before, syntax, keys, after)                                                          \
    do {                                                                                           \
        struct editor *e = start_editor(before, sizeof(before) - 1, syntax);                       \
        press_keys(e, keys);                                                                       \
        CHECK_TEXT(&e->doc, after);                                                                \
        stop_editor(e);                                                                            \
    } while (0)

static void test_new_lines(void)
{
    KEYS("", NULL, "<Enter>a", "\na\n");
    KEYS("", NULL, "a<Enter>b<Enter>", "a\nb\n");
    KEYS("a\r\nb\r\n", NULL, "<End><Enter>c", "a\r\nc\r\nb\r\n");
    KEYS("a\r\nb\nc\n", NULL, "<End><Enter>x", "a\r\nx\nb\nc\n"); /* most lines have LF */
    KEYS("a\r\nb\r\nc\n", NULL, "<C-End><Enter>x", "a\r\nb\r\nc\nx\r\n");
    KEYS("a\r\nb\r\nc\n", NULL, "<C-End><Enter>x<C-z>", "a\r\nb\r\nc\n");
    KEYS("a\nb", NULL, "<C-End><Enter>c", "a\nb\nc\n");
    KEYS("a\nb", NULL, "<C-End><Enter>c<C-z>", "a\nb");
    KEYS("a\nb", NULL, "<End><Enter>c", "a\nc\nb");
    KEYS("a\nb\n", NULL, "<C-End><Enter>c", "a\nb\nc\n");
    KEYS("  \tab\n", NULL, "<End><Enter>c", "  \tab\n  \tc\n");
    KEYS("    ab\n", NULL, "<Right><Right><Enter>", "  \n    ab\n");
}

static void test_deleting(void)
{
    KEYS("ab\n", NULL, "<Delete>", "b\n");
    KEYS("ab\n", NULL, "<End><Delete>", "ab\n");
    KEYS("ab\ncd\n", NULL, "<End><Delete>", "abcd\n");
    KEYS("ab\r\ncd\r\n", NULL, "<End><Delete>", "abcd\r\n");
    KEYS("ab\r\ncd\r\n", NULL, "<Down><Backspace>", "abcd\r\n");
    KEYS("ab\n", NULL, "<Backspace>", "ab\n");
    KEYS("caf\xc3\xa9\n", NULL, "<End><Backspace>", "caf\n");
    KEYS("e\xcc\x81x\n", NULL, "<Right><Backspace>", "x\n");
    KEYS("e\xcc\x81x\n", NULL, "<Delete>", "x\n");
    KEYS("\xe6\xbc\xa2x\n", NULL, "<Right><Backspace>", "x\n");
    KEYS("\xff\xfe\n", NULL, "<End><Backspace>", "\xff\n");
    {
        struct editor *e = START("ab\n");
        press_keys(e, "<Backspace><End><Delete>");
        CHECK(!doc_changed(&e->doc));
        stop_editor(e);
    }
}

static void test_brackets(void)
{
    KEYS("", "c", "if (a[0]) f(\"x\");", "if (a[0]) f(\"x\");\n");
    KEYS("", "c", "(", "()\n");
    KEYS("", "c", "(<Backspace>", "");
    KEYS("", "c", "(x<Backspace><Backspace>", "");
    KEYS("", "c", "(x", "(x)\n");
    KEYS("", "c", "(xy", "(xy)\n"); /* the cursor is behind x */
    KEYS("", "c", "'\\''", "'\\''\n");
    KEYS("", "c", "\"\\\"\"", "\"\\\"\"\n");
    KEYS("", "c", "// don't", "// don't\n");
    KEYS("ab\n", "c", "(", "(ab\n");           /* a letter follows */
    KEYS("", "c", "([{", "([{}])\n");
    KEYS("", "c", "([{}])x", "([{}])x\n");
    KEYS("", "c", "(<Right>)", "())\n");       /* the bracket has been passed */
    KEYS("", "c", "{<Enter>a<Enter>}", "{\na\n}\n");
    KEYS("", NULL, "\"a\" 'b'", "\"a\" 'b'\n");
    KEYS("", NULL, "\"", "\"\n");               /* never doubled in plain text */
    KEYS("", "markdown", "'", "'\n");
    KEYS("", "python", "\"\"\"a\"\"\"", "\"\"\"a\"\"\"\n");
    KEYS("", "c", "(<Delete>", "(\n");
    KEYS("", "c", "f(a, (b), c)", "f(a, (b), c)\n");
    KEYS("", "c", "[<S-Left>(", "()]\n");
    KEYS("", "c", "(<C-z>", "");
    KEYS("", "c", "\xc3\xa9'", "\xc3\xa9'\n"); /* behind a letter */
}

static void test_indenting(void)
{
    KEYS("a\nb\n\nc\n", NULL, "<S-Down><S-Down><S-Down><Tab>", "\ta\n\tb\n\nc\n");
    KEYS("\ta\n  b\n      c\nd", NULL, "<C-a><S-Tab>", "a\nb\n  c\nd");
    KEYS("a\nb\n", NULL, "<C-a><Tab><C-z>", "a\nb\n");
    KEYS("a\nb\n", NULL, "<C-a><Tab><Tab><S-Tab>", "\ta\n\tb\n");
    KEYS("\ta\n", NULL, "<End><S-Tab>x", "ax\n");
    KEYS("ab\n", NULL, "<Right><Tab>", "a\tb\n");
    {
        struct options o = default_options();
        struct editor e;
        o.spaces = true;
        CHECK(editor_init(&e, &o));
        press_keys(&e, "<Tab>a<Tab>b");
        CHECK_TEXT(&e.doc, "    a   b\n");
        editor_free(&e);
    }
}

static void test_undo(void)
{
    KEYS("", NULL, "one two<C-z>", "");
    KEYS("", NULL, "one<Left><Right>two<C-z>", "one\n");
    KEYS("", NULL, "one<wait 5000>two<C-z>", "one\n");
    KEYS("", NULL, "one<Backspace><Backspace><C-z>", "one\n");
    KEYS("", NULL, "one<Backspace><Backspace><C-z><C-z>", "");
    KEYS("", NULL, "one<C-z><C-y>", "one\n");
    KEYS("", NULL, "one<C-z>two<C-y>", "two\n"); /* a new change ends the repeating */
    KEYS("abc\n", NULL, "<S-End>x<C-z>", "abc\n");
    KEYS("abc\n", NULL, "<S-Right><S-Right>xy<C-z>", "abc\n");
    KEYS("a a a\n", NULL, "<C-r>a<Enter>bb<Enter>a<C-z>", "a a a\n");
    KEYS("a\n", NULL, "<paste>x\ny</paste><C-z>", "a\n");
    {
        struct editor *e = START("abc\ndef\n");
        press_keys(e, "<Down><Right>x");
        CHECK(doc_changed(&e->doc));
        press_keys(e, "<C-Home><C-z>");
        CHECK(!doc_changed(&e->doc));
        CHECK_NUMBER(e->doc.cursor.line, 1);
        CHECK_NUMBER(e->doc.cursor.off, 1);
        press_keys(e, "<C-y>");
        CHECK(doc_changed(&e->doc));
        CHECK_NUMBER(e->doc.cursor.off, 2);
        stop_editor(e);
    }
}

/* The oldest steps go when there are too many, the newest one stays whatever its size is. */
static void test_undo_limit(void)
{
    struct doc d;
    int i, undone = 0, drops = 0;
    size_t steps = 0;
    char *big = malloc(100000);

    CHECK(doc_init(&d));
    d.history.limit = 20000;
    memset(big, 'x', 100000);
    for (i = 0; i < 1000; i++) {
        CHECK_NUMBER(doc_insert_raw(&d, "0123456789", 10), DID);
        drops += d.history.count <= steps;
        steps = d.history.count;
        /* The records themselves count as well, not only the text in them. */
        CHECK(d.history.bytes >= steps * (sizeof(struct step) + sizeof(struct change) + 10));
        CHECK(d.history.bytes <= d.history.limit);
    }
    CHECK(drops > 0 && drops < 150); /* not at every change: each time all steps are moved */
    while (doc_undo(&d) == DID)
        undone++;
    CHECK(undone > 50 && undone < 1000);
    CHECK_NUMBER(doc_byte_count(&d), 10 * (1000 - undone) + 1);
    CHECK(doc_changed(&d)); /* the state of the file cannot be reached any more */
    CHECK_NUMBER(doc_insert_raw(&d, big, 100000), DID);
    CHECK_NUMBER(doc_undo(&d), DID);
    CHECK_NUMBER(doc_byte_count(&d), 10 * (1000 - undone) + 1);
    free(big);
    doc_free(&d);
}

static void test_clipboard(void)
{
    KEYS("abc def\n", NULL, "<S-Right><S-Right><C-c><End><C-v>", "abc defab\n");
    KEYS("abc def\n", NULL, "<S-Right><S-Right><C-x><End><C-v>", "c defab\n");
    KEYS("a\nb\nc\n", NULL, "<C-x><Down><C-v>", "b\na\nc\n");
    KEYS("a\nb\nc\n", NULL, "<C-c><C-v><C-v>", "a\na\na\nb\nc\n");
    KEYS("a\nb\n", NULL, "<Down><C-x>", "a\n");
    KEYS("a\nb", NULL, "<Down><C-x>", "a");
    KEYS("a\nb", NULL, "<Down><C-x><C-z>", "a\nb");
    KEYS("a\r\nb\r\n", NULL, "<S-Down><C-x><C-End><C-v>", "ba\r\n\r\n");
    KEYS("a\nb\n", NULL, "<C-a><C-x>", "\n");
    KEYS("", NULL, "ab<C-a><C-x>", "");
    KEYS("a\nb\n", NULL, "<C-a><C-x><C-v>", "a\nb\n");
    KEYS("abc\n", NULL, "<S-Right><Esc><Delete>", "ac\n");
    KEYS("abc\n", NULL, "<S-Right><S-Right><Delete>", "c\n");
}

static void test_paste(void)
{
    KEYS("", "c", "<paste>f(\n\t\"x\"\n</paste>", "f(\n\t\"x\"\n");
    KEYS("  a\n", NULL, "<End><paste>\nb</paste>", "  a\nb\n");
    KEYS("a\r\n", NULL, "<End><paste>b\nc</paste>", "ab\r\nc\r\n");
    KEYS("a\n", NULL, "<bytes 1b5b3230307e 620d0a630d64 01 1b 7f c29b ff 1b5b3230317e>",
         "b\nc\nd\xff" "a\n");
    KEYS("abc\n", NULL, "<S-Right><paste>x</paste>", "xbc\n");
}

static void test_literal(void)
{
    KEYS("", NULL, "<C-k><C-a><C-k><Esc><C-k><Tab><C-k><C-Space>", "\x01\x1b\t\0\n");
    KEYS("", "c", "<C-k>(", "(\n");
    KEYS("ab\n", NULL, "<Right><C-k><Enter>", "a\rb\n");
    KEYS("", NULL, "<C-k><F5>a", "a\n");
}

static void test_moving(void)
{
    struct editor *e = START("abcdef\nab\n\tx\nabcdef\n");

#define AT(keys, l, o)                                                                             \
    do {                                                                                           \
        press_keys(e, keys);                                                                       \
        CHECK_NUMBER(e->doc.cursor.line, l);                                                       \
        CHECK_NUMBER(e->doc.cursor.off, o);                                                        \
    } while (0)
    AT("<End>", 0, 6);
    AT("<Down>", 1, 2);
    AT("<Down>", 2, 2);
    AT("<Down>", 3, 6);
    AT("<Down>", 3, 6);
    AT("<Up><Up><Up>", 0, 6);
    AT("<Up>", 0, 6);
    AT("<Right>", 1, 0);
    AT("<Left>", 0, 6);
    AT("<C-Home><Left>", 0, 0);
    AT("<C-End>", 3, 6);
    AT("<Right>", 3, 6);
    AT("<C-g>3<Enter>", 2, 0);
    AT("<End><Home>", 2, 1);
    AT("<Home>", 2, 0);
    AT("<Home>", 2, 1);
    AT("<C-g>1:4<Enter>", 0, 3);
    AT("<C-g>3:5<Enter>", 2, 1);
    AT("<C-g>1:99999999999999999999999<Enter>", 0, 6);
    AT("<C-g>18446744073709551617<Enter>", 0, 6);
    CHECK_STRING(e->message, "There is no such line; the text has 4 lines");
    AT("<C-g>x<Enter>", 0, 6);
    CHECK_STRING(e->message, "Not a line number: write 12 or 12:5");
    AT("<C-g>0<Enter>", 0, 6);
    CHECK_STRING(e->message, "Not a line number: write 12 or 12:5");
    AT("<C-g>5<Enter>", 0, 6);
    stop_editor(e);

    e = START("int foo(bar);  // z\n next\n");
    AT("<C-Right>", 0, 4);
    AT("<C-Right>", 0, 7);
    AT("<C-Right>", 0, 8);
    AT("<C-Right>", 0, 11);
    AT("<C-Right>", 0, 15);
    AT("<C-Right><C-Right>", 0, 19);
    AT("<C-Right>", 1, 1);
    AT("<C-Left>", 1, 0);
    AT("<C-Left>", 0, 18);
    AT("<C-Left>", 0, 15);
    AT("<C-Left>", 0, 11);
    stop_editor(e);

    /* 21 lines in a window with room for 22 */
    e = START("\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n");
    AT("<PageDown>x", 20, 1);
    AT("<PageUp>", 0, 0);
    stop_editor(e);

    /* wide characters and marks */
    e = START("\xe6\xbc\xa2\xe5\xad\x97z\nabcdef\ne\xcc\x81x\n");
    AT("<Right>", 0, 3);
    AT("<Down>", 1, 2);
    AT("<Right><Up>", 0, 3); /* the middle of a wide character */
    AT("<Down>", 1, 3);      /* the column is not forgotten */
    AT("<C-End><Home><Right>", 2, 3);
    AT("<Left>", 2, 0);
    stop_editor(e);

    /* a very long line of marks without anything in front of them: words, one step to the left, and
     * all of that at once and not in minutes */
    {
        size_t n = 200000, i;
        char *marks = malloc(2 * n + 1);
        clock_t began = clock();
        for (i = 0; i < 2 * n; i += 2)
            memcpy(marks + i, "\xcc\x81", 2);
        marks[2 * n] = '\n';
        e = start_editor(marks, 2 * n + 1, NULL);
        AT("<End>", 0, 2 * n);
        AT("<C-Left>", 0, 0);
        AT("<C-Right>", 0, 2 * n);
        CHECK((clock() - began) / CLOCKS_PER_SEC < 10);
        stop_editor(e);
        free(marks);
    }
}

/* ---- the model ------------------------------------------------------------------------------- */

struct model {
    char s[8192];
    size_t n, at, mark;
    bool selecting;
    size_t want;
    char clip[8192];
    size_t clip_len;
};

struct snapshot {
    char *s;
    size_t n, before;
};

/* The characters that occur, and how wide they are. -1: up to the next tab stop, 0: a mark. */
static const struct sign {
    const char *s;
    int width;
} signs[] = {
    {"a", 1}, {"b", 1}, {" ", 1}, {"\t", -1}, {"/", 1}, {"*", 1}, {"\"", 1}, {"'", 1}, {"`", 1},
    {"$", 1}, {"{", 1}, {"}", 1}, {"\\", 1}, {"#", 1}, {"\xc3\xa9", 1}, {"\xe6\xbc\xa2", 2},
    {"\xcc\x81", 0}, {"\xff", 4}, {"\r", 2}, {"\x01", 2}, {"\xe2\x80\x8b", 8},
};
#define SIGNS (sizeof signs / sizeof signs[0])

static size_t line_start(const struct model *m, size_t at)
{
    while (at > 0 && m->s[at - 1] != '\n')
        at--;
    return at;
}

/* End of the visible part of the line that starts at `start`. */
static size_t line_stop(const struct model *m, size_t start)
{
    size_t i = start;

    while (i < m->n && m->s[i] != '\n')
        i++;
    if (i < m->n && i > start && m->s[i - 1] == '\r')
        i--;
    return i;
}

static const struct sign *sign_at(const struct model *m, size_t at)
{
    size_t i;

    for (i = 0; i < SIGNS; i++)
        if (memcmp(m->s + at, signs[i].s, strlen(signs[i].s)) == 0)
            return &signs[i];
    abort();
}

/* The next place for the cursor behind `at`, and the width of what lies between. */
static size_t step(const struct model *m, size_t at, size_t stop, size_t col, size_t *width)
{
    const struct sign *g = sign_at(m, at);
    bool base = g->width == 1 || g->width == 2;

    if (g->s[0] == '\r' || g->s[0] == '\x01')
        base = false;
    *width = g->width < 0 ? 4 - col % 4 : g->width == 0 ? 8 : (size_t)g->width;
    at += strlen(g->s);
    while (base && at < stop && sign_at(m, at)->width == 0)
        at += 2;
    return at;
}

static size_t model_column(const struct model *m, size_t at)
{
    size_t i = line_start(m, at), stop = line_stop(m, i), col = 0, width;

    while (i < at) {
        i = step(m, i, stop, col, &width);
        col += width;
    }
    return col;
}

static size_t at_column(const struct model *m, size_t start, size_t want)
{
    size_t i = start, stop = line_stop(m, start), col = 0, width, next;

    while (i < stop) {
        next = step(m, i, stop, col, &width);
        if (col + width > want)
            break;
        i = next;
        col += width;
    }
    return i;
}

/* The first place for the cursor at `at` or behind it. */
static size_t settle(const struct model *m, size_t at)
{
    size_t i = line_start(m, at), stop = line_stop(m, i), width;

    if (at > stop)
        return stop;
    while (i < at)
        i = step(m, i, stop, 0, &width);
    return i;
}

static void model_change(struct model *m, size_t from, size_t to, const char *s, size_t n)
{
    memmove(m->s + from + n, m->s + to, m->n - to);
    memcpy(m->s + from, s, n);
    m->n = m->n - (to - from) + n;
    m->at = settle(m, from + n);
    m->want = model_column(m, m->at);
    m->selecting = false;
}

static bool model_selection(const struct model *m, size_t *a, size_t *b)
{
    *a = m->selecting && m->mark < m->at ? m->mark : m->at;
    *b = m->selecting && m->mark > m->at ? m->mark : m->at;
    return *a != *b;
}

static size_t before(const struct model *m, size_t at)
{
    size_t start = line_start(m, at), i = start, stop = line_stop(m, start), width, next;

    if (at == start) {
        /* the end of the line before, whose line end may have two characters */
        return line_stop(m, line_start(m, start - 1));
    }
    while ((next = step(m, i, stop, 0, &width)) < at)
        i = next;
    return i;
}

static size_t behind(const struct model *m, size_t at)
{
    size_t start = line_start(m, at), stop = line_stop(m, start), width;

    if (at < stop)
        return step(m, at, stop, 0, &width);
    while (m->s[at] != '\n')
        at++;
    return at + 1;
}

static void compare(const struct doc *d, const struct model *m, int round)
{
    size_t n, i, line = 0;
    char *got = doc_bytes(d, &n);

    CHECK_BYTES(got, n, m->s, m->n);
    for (i = 0; i < m->at; i++)
        line += m->s[i] == '\n';
    CHECK_NUMBER(d->cursor.line, line);
    CHECK_NUMBER(d->cursor.off, m->at - line_start(m, m->at));
    CHECK_NUMBER(doc_column(d, d->cursor), model_column(m, m->at));
    CHECK_NUMBER(d->column, m->want);
    CHECK_NUMBER(d->selecting, m->selecting);
    if (failures)
        printf("in round %d\n", round);
    free(got);
}

/* The colours after many changes have to be those of a fresh start. */
static void compare_colours(struct doc *d, struct random *r, int round)
{
    static uint8_t got[8192], wanted[8192];
    struct syntax fresh;
    uint32_t state = 0;
    size_t i, upto = d->text.count;

    /* Sometimes only a part is worked out, as when a long text is shown in pieces. */
    if (random_below(r, 3) == 0)
        highlight_advance(&d->colours, &d->text, random_below(r, upto), random_below(r, 40));
    if (random_below(r, 3) == 0)
        return;
    while (!highlight_advance(&d->colours, &d->text, upto, 60))
        ;
    syntax_init(&fresh, d->colours.syntax.lang);
    for (i = 0; i < upto; i++) {
        size_t n = text_len(&d->text, i);
        const char *s = n ? text_line(&d->text, i)->s : "";
        syntax_line(&fresh, state, s, n, wanted);
        state = syntax_line(&fresh, state, s, n, NULL);
        highlight_line(&d->colours, &d->text, i, got);
        if (memcmp(got, wanted, n) != 0) {
            printf("colours of line %zu in round %d\n", i, round);
            failures++;
            break;
        }
    }
    syntax_free(&fresh);
}

static void random_run(const char *language, uint64_t seed, int rounds)
{
    struct random r = {seed};
    struct doc d;
    struct model *m = calloc(1, sizeof *m);
    struct snapshot *old = calloc((size_t)rounds + 2, sizeof *old);
    size_t steps = 0;
    int round;

    CHECK(doc_init(&d));
    d.autoclose = false;
    load_doc(&d, "", 0);
    d.tail = TAIL_NONE; /* the model knows only the bytes */
    highlight_reset(&d.colours, language_by_name(language));
    old[0].s = calloc(1, 1);
    for (round = 0; round < rounds && !failures; round++) {
        size_t a, b, was = m->at, i;
        bool selected = model_selection(m, &a, &b), shift = random_below(&r, 4) == 0;
        uint32_t cp;
        char buf[64];
        const char *s;
        int what = (int)random_below(&r, 24);

        if (m->n > 400 && what < 12)
            what = 20;
        switch (what) {
        case 0: case 1: case 2: case 3: case 4: case 5: case 6: {
            s = signs[random_below(&r, SIGNS)].s;
            if (utf8_decode(s, strlen(s), &cp) && cp >= 32) {
                doc_type(&d, cp);
                model_change(m, a, b, s, strlen(s));
            } else {
                doc_insert_raw(&d, s, strlen(s));
                model_change(m, a, b, s, strlen(s));
            }
            break;
        }
        case 7: case 8:
            doc_enter(&d);
            i = line_start(m, a);
            buf[0] = '\n';
            for (cp = 1; i < a && cp < 60 && (m->s[i] == ' ' || m->s[i] == '\t'); i++)
                buf[cp++] = m->s[i];
            if (cp == 60) { /* the model gives up here, the document does not */
                doc_undo(&d);
                cp = 0;
                round = rounds;
                break;
            }
            if (!selected && a + 1 < m->n && m->s[a] == '\r' && m->s[a + 1] == '\n') {
                /* This line keeps its CR LF, and the new one gets LF. */
                memmove(buf, buf + 1, cp - 1);
                buf[cp - 1] = '\n';
                model_change(m, a + 2, a + 2, buf, cp);
                m->at--;
                m->want = model_column(m, m->at);
                break;
            }
            model_change(m, a, b, buf, cp);
            break;
        case 9:
            doc_backspace(&d);
            if (selected)
                model_change(m, a, b, "", 0);
            else if (m->at > 0)
                model_change(m, before(m, m->at), m->at, "", 0);
            break;
        case 10:
            doc_delete(&d);
            if (selected)
                model_change(m, a, b, "", 0);
            else if (m->at < m->n)
                model_change(m, m->at, behind(m, m->at), "", 0);
            break;
        case 11:
            doc_insert_foreign(&d, "a\r\n\x02*/b\n\r", 10, false);
            model_change(m, a, b, "a\n*/b\n\n", 7);
            break;
        case 12: case 13: case 14: case 15: case 16: case 17: {
            static const enum motion motions[] = {MOVE_LEFT, MOVE_RIGHT, MOVE_UP,
                                                  MOVE_DOWN, MOVE_LINE_END, MOVE_TEXT_START};
            enum motion move = motions[what - 12];
            size_t start = line_start(m, m->at);
            doc_move(&d, move, shift, 5);
            if (shift && !m->selecting)
                m->mark = m->at;
            m->selecting = shift;
            if (move == MOVE_LEFT && m->at > 0)
                m->at = before(m, m->at);
            else if (move == MOVE_RIGHT && m->at < m->n)
                m->at = behind(m, m->at);
            else if (move == MOVE_UP && start > 0)
                m->at = at_column(m, line_start(m, start - 1), m->want);
            else if (move == MOVE_DOWN) {
                for (i = m->at; i < m->n && m->s[i] != '\n'; i++)
                    ;
                if (i < m->n)
                    m->at = at_column(m, i + 1, m->want);
            } else if (move == MOVE_LINE_END)
                m->at = line_stop(m, start);
            else if (move == MOVE_TEXT_START)
                m->at = 0;
            if (move != MOVE_UP && move != MOVE_DOWN)
                m->want = model_column(m, m->at);
            break;
        }
        case 18:
            if (selected) {
                doc_copy(&d);
                memcpy(m->clip, m->s + a, b - a);
                m->clip_len = b - a;
            }
            break;
        case 19:
            if (m->clip_len && m->n + m->clip_len < sizeof m->s / 2) {
                doc_paste(&d);
                model_change(m, a, b, m->clip, m->clip_len);
            }
            break;
        case 20:
            if (random_below(&r, 6) && m->n < 400)
                break;
            doc_select_all(&d);
            was = m->n;
            if (doc_cut(&d) == NOTHING) {
                doc_unselect(&d);
                m->selecting = false;
                m->at = m->want = 0;
                break;
            }
            memcpy(m->clip, m->s, m->n);
            m->clip_len = m->n;
            model_change(m, 0, m->n, "", 0);
            break;
        case 21: case 22: {
            size_t done = d.history.done;
            CHECK_NUMBER(doc_undo(&d), done ? DID : NOTHING);
            if (done) {
                /* The state from which the step started. */
                memcpy(m->s, old[done - 1].s, old[done - 1].n);
                m->n = old[done - 1].n;
                m->at = old[done].before;
                m->want = model_column(m, m->at);
                m->selecting = false;
            }
            break;
        }
        default: {
            size_t done = d.history.done;
            if (doc_redo(&d) == DID) {
                memcpy(m->s, old[done + 1].s, old[done + 1].n);
                m->n = old[done + 1].n;
                m->selecting = false;
                for (i = 0, m->at = 0; i < d.cursor.line; m->at++)
                    i += m->s[m->at] == '\n';
                m->at += d.cursor.off;
                m->want = model_column(m, m->at);
            }
            break;
        }
        }
        d.tail = TAIL_NONE;
        compare(&d, m, round);
        if (failures)
            printf("after operation %d in %s\n", what, language);
        compare_colours(&d, &r, round);
        if (what < 21) {
            size_t done = d.history.done;
            if (done > steps || (done == steps && done && what < 21)) {
                /* The step is new, or the last one has grown. */
                if (done > steps || !old[done].s)
                    old[done].before = was;
                old[done].s = realloc(old[done].s, m->n + 1);
                memcpy(old[done].s, m->s, m->n);
                old[done].n = m->n;
            }
        }
        steps = d.history.done;
        if (what < 21 && d.history.done == d.history.count)
            steps = d.history.done;
        CHECK_NUMBER(doc_changed(&d), d.history.done != d.history.saved);
        if (random_below(&r, 500) == 0)
            history_mark_saved(&d.history);
    }
    for (round = 0; round < rounds + 2; round++)
        free(old[round].s);
    free(old);
    free(m);
    doc_free(&d);
}

int main(int argc, char **argv)
{
    int rounds = argc > 1 ? atoi(argv[1]) : 25000;
    size_t n, i;
    const struct language *l = language_list(&n);

    test_line_ends();
    test_new_lines();
    test_deleting();
    test_brackets();
    test_indenting();
    test_undo();
    test_undo_limit();
    test_clipboard();
    test_paste();
    test_literal();
    test_moving();
    for (i = 0; i < n && !failures; i++)
        random_run(l[i].name, 100 + i, rounds);
    return finish("doc");
}
