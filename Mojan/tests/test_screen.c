/* The picture of the window, and that a terminal shows it after any row of updates. */
#include "support.h"
#include "vt.h"

#include "mem.h"
#include "utf8.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Compares row `row` of the window for a text, the state after some keys and a size. */
#define ROW(e, row, wanted) CHECK_STRING(row_of(screen_text(e), row), wanted)
#define COLOURS(e, row, wanted) CHECK_STRING(row_of(screen_colours(e), row), wanted)
#define START(text) start_editor(text, sizeof(text) - 1, NULL)

static void set_name(struct editor *e, const char *name)
{
    mem_free(e->name);
    e->name = mem_alloc(strlen(name) + 1);
    strcpy(e->name, name);
}

static void test_start(void)
{
    struct editor *e = START("");

    ROW(e, 0, "");
    ROW(e, 1, "~");
    ROW(e, 21, "~");
    ROW(e, 7, "~                                 mojan 1.0.0");
    ROW(e, 8, "~                             a small text editor");
    ROW(e, 22, "[no name]                                                          Line 1, Col 1");
    ROW(e, 23, "Ctrl+S save   Ctrl+F find   Ctrl+Q quit   F1 all keys");
    press_keys(e, "a");
    ROW(e, 7, "~");
    ROW(e, 22, "[no name] *                                                        Line 1, Col 2");
    stop_editor(e);
}

static void test_status(void)
{
    struct editor *e = START("a\r\nb\r\n");

    editor_resize(e, 5, 40);
    set_name(e, "a.txt");
    ROW(e, 3, "a.txt  CRLF                Line 1, Col 1");
    e->options.read_only = true;
    ROW(e, 3, "a.txt  read-only  CRLF     Line 1, Col 1");
    e->options.read_only = false;
    press_keys(e, "x");
    ROW(e, 3, "a.txt *  CRLF              Line 1, Col 2");
    set_name(e, "/a/very/long/path/to/some/file.txt");
    ROW(e, 3, "...o/some/file.txt *  CRLF Line 1, Col 2");
    stop_editor(e);

    e = START("a\n");
    set_name(e, "/a/very/long/path/to/some/file.txt");
    editor_resize(e, 5, 30);
    ROW(e, 3, "...some/file.txt Line 1, Col 1");
    editor_resize(e, 5, 15);
    ROW(e, 3, ". Line 1, Col 1");
    editor_resize(e, 5, 14);
    ROW(e, 3, "Line 1, Col 1");
    editor_resize(e, 5, 6);
    ROW(e, 3, "Line 1");
    set_name(e, "\x1b[2J\x07\xff");
    editor_resize(e, 5, 60);
    ROW(e, 3, "^[[2J^G<ff>                                    Line 1, Col 1");
    stop_editor(e);
}

static void test_long_message(void)
{
    struct editor *e = START("a\n");

    editor_resize(e, 5, 40);
    editor_say(e, "%s", "Not saved: /a/very/long/path/to/some/file.txt: No space left on device");
    ROW(e, 4, "Not saved: /a... No space left on device");
    CHECK_NUMBER(strlen(row_of(screen_text(e), 4)), 40);
    editor_say(e, "%s", "1234567890123456789012345678901234567890");
    ROW(e, 4, "1234567890123456789012345678901234567890");
    editor_say(e, "%s", "\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2: \xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2");
    editor_resize(e, 5, 13);
    ROW(e, 4, "\xe6\xbc\xa2\xe6\xbc\xa2...\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2");
    editor_say(e, "%s", "Without a name the end is cut");
    ROW(e, 4, "Without a nam");
    stop_editor(e);
}

static void test_large_numbers(void)
{
    char *s = malloc(1000001);
    struct editor *e;

    memset(s, 'x', 1000000);
    e = start_editor(s, 1000000, NULL);
    press_keys(e, "<End>");
    ROW(e, 22, "[no name]                                                    Line 1, Col 1000001");
    memset(s, '\n', 1000000);
    stop_editor(e);
    e = start_editor(s, 1000000, NULL);
    press_keys(e, "<C-End>");
    CHECK_NUMBER(e->doc.cursor.line, 999999);
    ROW(e, 22, "[no name]                                                    Line 1000000, Col 1");
    stop_editor(e);
    e = start_editor(s, 66000, NULL);
    press_keys(e, "<C-End>x<C-Home>");
    CHECK_NUMBER(doc_byte_count(&e->doc), 66001);
    stop_editor(e);
    free(s);
}

static void test_characters(void)
{
    struct editor *e = START("Zo\xc3\xab\n\xe6\xbc\xa2\xe5\xad\x97|\n\xff\x01\x7f\0\xc2\x9b|\n"
                             "a\tb\te\xcc\x81|\n\xf0\x9f\x98\x80|\n\xe2\x80\xae|\n");

    ROW(e, 0, "Zo\xc3\xab");
    ROW(e, 1, "\xe6\xbc\xa2\xe5\xad\x97|");
    ROW(e, 2, "<ff>^A^?^@<U+009B>|");
    COLOURS(e, 2, "xxxxxxxxxxxxxxxxxx............................................................"
                  "..");
    ROW(e, 3, "a   b   e\xcc\x81|");
    ROW(e, 4, "\xf0\x9f\x98\x80|");
    ROW(e, 5, "<U+202E>|");
    press_keys(e, "<Down><End>");
    ROW(e, 22, "[no name]                                                          Line 2, Col 6");
    press_keys(e, "<Down><End>");
    ROW(e, 22, "[no name]                                                         Line 3, Col 20");
    press_keys(e, "<Down><End>");
    ROW(e, 22, "[no name]                                                         Line 4, Col 11");
    press_keys(e, "<Down><End>");
    ROW(e, 22, "[no name]                                                          Line 5, Col 4");
    stop_editor(e);
}

static void test_long_line(void)
{
    struct editor *e = START("0123456789012345678901234567890123456789\n"
                             "0123456789012345678901234567890123456789x\n"
                             "\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2"
                             "\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2"
                             "\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2"
                             "\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\n");

    editor_resize(e, 6, 40);
    ROW(e, 0, "0123456789012345678901234567890123456789"); /* the last column is used */
    ROW(e, 1, "012345678901234567890123456789012345678>");
    ROW(e, 2, "\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2"
              "\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2"
              "\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2\xe6\xbc\xa2 >");
    press_keys(e, "<Down><End>");
    ROW(e, 1, "<45678901234567890123456789x");
    ROW(e, 0, "<45678901234567890123456789");
    stop_editor(e);
}

/* Colours and marks have to be right for every horizontal place of the view. */
static void test_shifted_view(void)
{
    static const char line[] = "int a = \"\xe6\xbc\xa2\"; // needle \xff needle \t needle 12345";
    struct editor *e = start_editor(line, sizeof line - 1, "c");
    struct screen all, part;
    int left, col;

    press_keys(e, "<C-f>needle<Tab>");
    memset(&all, 0, sizeof all);
    memset(&part, 0, sizeof part);
    editor_resize(e, 5, 100);
    while (!editor_prepare(e))
        ;
    CHECK(screen_resize(&all, 5, 100));
    screen_draw(&all, e);
    editor_resize(e, 5, 20);
    CHECK(screen_resize(&part, 5, 20));
    for (left = 0; left < 60; left++) {
        e->left = (size_t)left;
        screen_draw(&part, e);
        for (col = 1; col < 19; col++) {
            const struct cell *a = &all.cells[left + col], *b = &part.cells[col];
            bool cut = (col == 1 && a->width == 0) || (col == 18 && a->width == 2);
            CHECK_NUMBER(b->mark, a->mark);
            if (!cut)
                CHECK(a->glyph == b->glyph && a->face == b->face && a->width == b->width);
            else
                CHECK(b->glyph == ' ' && b->width == 1);
        }
    }
    screen_free(&all);
    screen_free(&part);
    stop_editor(e);
}

static void test_small_windows(void)
{
    struct editor *e = START("ab\nc");

    editor_resize(e, 1, 1);
    CHECK_STRING(screen_text(e), "a\n");
    press_keys(e, "<Right>");
    CHECK_STRING(screen_text(e), "b\n");
    editor_resize(e, 2, 5);
    CHECK_STRING(screen_text(e), "ab\nc\n");
    press_keys(e, "<C-f>");
    CHECK_STRING(screen_text(e), "ab\nFi\n");
    press_keys(e, "c");
    CHECK_STRING(screen_text(e), "c\nFic\n");
    press_keys(e, "<Esc>");
    editor_resize(e, 3, 5);
    CHECK_STRING(screen_text(e), "ab\nLine\n\n");
    editor_resize(e, 100000, 100000);
    CHECK_NUMBER(e->rows, 100000); /* the terminal part limits it to what a screen can hold */
    stop_editor(e);
}

static void test_help(void)
{
    struct editor *e = START("text\n");
    char keys[64];
    const char *text;
    size_t i;

    press_keys(e, "<F1>");
    ROW(e, 0, "Ctrl+S           save                   Shift+Tab        indent less");
    ROW(e, 23, "Any key goes back to the text");
    for (i = 0; editor_help(i, keys, &text); i++) {
        CHECK(strstr(screen_text(e), text) != NULL);
        CHECK(strstr(screen_text(e), keys) != NULL);
    }
    CHECK(i > 20);
    CHECK_NUMBER(editor_help_last(e), 0);
    editor_resize(e, 12, 40);
    CHECK_NUMBER(editor_help_last(e), i - 10);
    ROW(e, 0, "Ctrl+S           save");
    ROW(e, 11, "Down shows more, other keys go back to t");
    press_keys(e, "<Down>");
    ROW(e, 0, "Ctrl+O, F12      save as");
    press_keys(e, "<PageDown><PageUp>");
    ROW(e, 0, "Ctrl+O, F12      save as");
    press_keys(e, "<PageDown><PageDown><PageDown><PageDown><PageDown>");
    ROW(e, 9, "Ctrl+L           draw the screen again");
    press_keys(e, "<PageUp><PageUp><PageUp><PageUp><PageUp><Up><Up>");
    ROW(e, 0, "Ctrl+S           save");
    press_keys(e, "x");
    ROW(e, 0, "text");
    CHECK_TEXT(&e->doc, "text\n");
    stop_editor(e);
}

/* ---- updates --------------------------------------------------------------------------------- */

static void compare_with_terminal(const struct screen *s, const struct vt *t, enum colour_mode mode)
{
    int row, col;
    char look[64];

    CHECK_NUMBER(t->errors, 0);
    CHECK_NUMBER(t->row, s->cursor_row);
    CHECK_NUMBER(t->col, s->cursor_col);
    CHECK(t->cursor);
    for (row = 0; row < s->rows; row++)
        for (col = 0; col < s->cols; col++) {
            const struct cell *c = &s->cells[row * s->cols + col];
            const struct vt_cell *v = &t->cells[row * t->cols + col];
            char text[64] = "";
            const char *entry;
            if (c->width == 0) {
                /* The right half; a terminal that shows the character smaller has a blank. */
                CHECK(v->text[0] == '\0' || (t->narrow_emoji && strcmp(v->text, " ") == 0));
                continue;
            }
            if (c->glyph & GLYPH_POOL) {
                entry = s->pool + (c->glyph & ~GLYPH_POOL);
                memcpy(text, entry + 1, (unsigned char)entry[0]);
                text[(unsigned char)entry[0]] = '\0';
            } else {
                text[utf8_encode(c->glyph, text)] = '\0';
            }
            CHECK_STRING(v->text, text);
            CHECK_STRING(v->look, screen_look(mode, (enum face)c->face, (enum mark)c->mark, look));
            if (failures)
                return;
        }
}

/* The random keys also save; that must not leave files behind. */
static int refuse_open(const char *path, int flags, mode_t mode)
{
    (void)path, (void)flags, (void)mode;
    errno = EROFS;
    return -1;
}

/* Random keys in windows of random sizes: a terminal that gets only the differences shows the
 * same as the picture in memory. */
static void test_updates(void)
{
    static const char *const keys[] = {
        "a", "int ", "/", "*", "\"", "漢", "😀", "e\xcc\x81", "<Tab>", "<Enter>", "<Enter>", "<Up>",
        "<Down>", "<Left>", "<Right>", "<S-Left>", "<S-Up>", "<C-z>", "<C-z>", "<C-y>", "<Home>",
        "<End>", "<PageUp>", "<PageDown>", "<C-Home>", "<C-End>", "<Backspace>", "<Delete>",
        "<C-k><C-b>", "<C-x>", "<C-v>", "<C-f>", "<Esc>", "<F1>", "<C-a>", "<C-g>", "<F3>",
        "<C-r>", "<C-o>", "<C-j>", "<bytes 1b5b3230307eff1b5b3230317e>", "<wait 3000>", "aaaa aaaa",
        "👩\xe2\x80\x8d💻",
    };
    struct random r = {5};
    int run, step;
    struct system_calls no_files = real_calls;

    no_files.open = refuse_open;
    sys = &no_files;
    for (run = 0; run < 300 && !failures; run++) {
        struct editor *e = START("int main(void)\n{\n\treturn 0; /* nothing */\n}\n");
        struct screen now, next, swap;
        struct vt t;
        struct output o;
        bool known = false;
        enum colour_mode mode = (enum colour_mode)(run % 4);
        int rows = 1 + (int)random_below(&r, 12), cols = 1 + (int)random_below(&r, 50);

        highlight_reset(&e->doc.colours, language_by_name("c"));
        memset(&now, 0, sizeof now);
        memset(&next, 0, sizeof next);
        memset(&o, 0, sizeof o);
        vt_init(&t, rows, cols);
        t.narrow_emoji = run & 1;
        t.wrap = false; /* the program switches it off when it starts */
        editor_resize(e, rows, cols);
        for (step = 0; step < 150 && !failures; step++) {
            press_keys(e, keys[random_below(&r, sizeof keys / sizeof keys[0])]);
            if (e->finished)
                break;
            if (random_below(&r, 25) == 0) {
                rows = 1 + (int)random_below(&r, 12);
                cols = 1 + (int)random_below(&r, 50);
                editor_resize(e, rows, cols);
                vt_resize(&t, rows, cols);
                known = false;
            }
            editor_prepare(e);
            CHECK(screen_resize(&next, rows, cols));
            screen_draw(&next, e);
            o.len = 0;
            screen_update(&o, known ? &now : NULL, &next, mode);
            vt_feed(&t, o.s, o.len);
            compare_with_terminal(&next, &t, mode);
            swap = now;
            now = next;
            next = swap;
            known = true;
        }
        vt_free(&t);
        screen_free(&now);
        screen_free(&next);
        mem_free(o.s);
        stop_editor(e);
    }
    sys = &real_calls;
}

static size_t update_size(struct editor *e, struct screen *now, struct screen *next, const char *keys)
{
    struct output o;
    struct screen swap;
    size_t n;

    memset(&o, 0, sizeof o);
    if (keys)
        press_keys(e, keys);
    editor_prepare(e);
    CHECK(screen_resize(next, e->rows, e->cols));
    screen_draw(next, e);
    screen_update(&o, keys ? now : NULL, next, COLOUR_FULL);
    swap = *now;
    *now = *next;
    *next = swap;
    n = o.len;
    mem_free(o.s);
    return n;
}

static void test_update_size(void)
{
    struct editor *e = START("int a = 1; /* one */\nint b = 2;\nint c = 3;\n");
    struct screen now, next;

    memset(&now, 0, sizeof now);
    memset(&next, 0, sizeof next);
    highlight_reset(&e->doc.colours, language_by_name("c"));
    editor_resize(e, 50, 200);
    update_size(e, &now, &next, NULL);
    CHECK(update_size(e, &now, &next, "<Down>") < 250); /* the first message disappears */
    CHECK(update_size(e, &now, &next, "<Down>") < 60);
    CHECK(update_size(e, &now, &next, "<Left>") < 60);
    CHECK(update_size(e, &now, &next, "x") < 250);
    CHECK(update_size(e, &now, &next, "<wait 5000>") < 60);
    screen_free(&now);
    screen_free(&next);
    stop_editor(e);
}

/* ---- colours --------------------------------------------------------------------------------- */

static double part(int v)
{
    double x = v / 255.0;

    return x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4);
}

/* Relative luminance after WCAG. */
static double light(int r, int g, int b)
{
    return 0.2126 * part(r) + 0.7152 * part(g) + 0.0722 * part(b);
}

static double contrast(double a, double b)
{
    return a > b ? (a + 0.05) / (b + 0.05) : (b + 0.05) / (a + 0.05);
}

static double palette_light(int n)
{
    static const int steps[] = {0, 95, 135, 175, 215, 255};

    if (n >= 232)
        return light(8 + (n - 232) * 10, 8 + (n - 232) * 10, 8 + (n - 232) * 10);
    n -= 16;
    return light(steps[n / 36], steps[n / 6 % 6], steps[n % 6]);
}

/* Nobody knows the background, so every colour has to stand out from black and from white. */
static void test_contrast(void)
{
    int face;

    for (face = 0; face < FACE_COUNT; face++) {
        char look[64];
        const char *p;
        int a, b, c;
        double l = -1;
        screen_look(COLOUR_FULL, (enum face)face, MARK_NONE, look);
        if ((p = strstr(look, "38;2;")) != NULL && sscanf(p, "38;2;%d;%d;%d", &a, &b, &c) == 3)
            l = light(a, b, c);
        CHECK(l < 0 || (contrast(l, 0) >= 3.5 && contrast(l, 1) >= 3.5));
        screen_look(COLOUR_256, (enum face)face, MARK_NONE, look);
        l = -1;
        if ((p = strstr(look, "38;5;")) != NULL && sscanf(p, "38;5;%d", &a) == 1)
            l = palette_light(a);
        CHECK(l < 0 || (contrast(l, 0) >= 3.5 && contrast(l, 1) >= 3.5));
        if (l >= 0 && (contrast(l, 0) < 3.5 || contrast(l, 1) < 3.5))
            printf("face %d: %.2f on black, %.2f on white\n", face, contrast(l, 0), contrast(l, 1));
        screen_look(COLOUR_NEVER, (enum face)face, MARK_NONE, look);
        CHECK(!strstr(look, "3") && !strstr(look, "4;"));
    }
}

int main(void)
{
    test_start();
    test_status();
    test_long_message();
    test_large_numbers();
    test_characters();
    test_long_line();
    test_shifted_view();
    test_small_windows();
    test_help();
    test_updates();
    test_update_size();
    test_contrast();
    return finish("screen");
}
