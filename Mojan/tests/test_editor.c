/* Commands, questions, search and replace, without files. */
#include "support.h"

#include "mem.h"

#include <stdlib.h>
#include <string.h>

#define START(text) start_editor(text, sizeof(text) - 1, NULL)
#define ROW(e, row, wanted) CHECK_STRING(row_of(screen_text(e), row), wanted)
#define COLOURS(e, row, wanted) CHECK(strncmp(row_of(screen_colours(e), row), wanted,              \
                                              strlen(wanted)) == 0)
#define LAST 23
#define AT(e, l, o)                                                                                \
    do {                                                                                           \
        CHECK_NUMBER((e)->doc.cursor.line, l);                                                     \
        CHECK_NUMBER((e)->doc.cursor.off, o);                                                      \
    } while (0)
/* Text, keys, text afterwards. */
#define KEYS(before, keys, after)                                                                  \
    do {                                                                                           \
        struct editor *k = START(before);                                                          \
        press_keys(k, keys);                                                                       \
        CHECK_TEXT(&k->doc, after);                                                                \
        stop_editor(k);                                                                            \
    } while (0)

static void test_find(void)
{
    struct editor *e = START("foo bar foo\nx foo\n");

    press_keys(e, "<C-f>f");
    AT(e, 0, 0);
    ROW(e, LAST, "Find: f                                                                   1 of 3");
    press_keys(e, "oo");
    ROW(e, LAST, "Find: foo                                                                 1 of 3");
    COLOURS(e, 0, "CCC.....MMM.....");
    COLOURS(e, 1, "..MMM...");
    press_keys(e, "<Enter>");
    AT(e, 0, 8);
    ROW(e, LAST, "Find: foo                                                                 2 of 3");
    COLOURS(e, 0, "MMM.....CCC.....");
    press_keys(e, "<Down>");
    AT(e, 1, 2);
    press_keys(e, "<Enter>");
    AT(e, 0, 0);
    ROW(e, LAST, "Find: foo                                     1 of 3, continued at the other end");
    press_keys(e, "<Up>");
    AT(e, 1, 2);
    ROW(e, LAST, "Find: foo                                     3 of 3, continued at the other end");
    press_keys(e, "<Up>");
    ROW(e, LAST, "Find: foo                                                                 2 of 3");
    AT(e, 0, 8);
    press_keys(e, "x");
    ROW(e, LAST, "Find: foox                                                             not found");
    AT(e, 0, 0);
    press_keys(e, "<Enter><Up><Down><Backspace>");
    AT(e, 0, 0);
    press_keys(e, "<Down><Esc>");
    AT(e, 0, 0); /* back at the start */
    COLOURS(e, 0, "................");
    press_keys(e, "<F3>");
    AT(e, 0, 8);
    CHECK_STRING(e->message, "2 of 3");
    press_keys(e, "<S-F3>");
    AT(e, 0, 0);
    press_keys(e, "<S-F3>");
    AT(e, 1, 2);
    CHECK_STRING(e->message, "3 of 3, continued at the other end");
    COLOURS(e, 1, "..CCC...");
    press_keys(e, "<Left>");
    COLOURS(e, 1, "........");
    /* An empty search takes the last one again; Tab and Ctrl+J stay at the match. */
    press_keys(e, "<C-Home><C-f><Enter>");
    ROW(e, LAST, "Find: foo                                                                 1 of 3");
    press_keys(e, "<Enter><Tab>");
    AT(e, 0, 8);
    CHECK_NUMBER(e->question, ASK_NOTHING);
    press_keys(e, "<C-f>foo<Down><C-j>");
    AT(e, 1, 2);
    CHECK_TEXT(&e->doc, "foo bar foo\nx foo\n");
    stop_editor(e);

    e = START("aaa\n");
    press_keys(e, "<C-f>aa");
    CHECK_NUMBER(e->finder_stale, true); /* the search is done when there is time for it */
    ROW(e, LAST, "Find: aa                                                                  1 of 2");
    press_keys(e, "<Enter>");
    AT(e, 0, 1);
    COLOURS(e, 0, "MCC.");
    stop_editor(e);

    e = START("a\0needle\n\xff Needle NEEDLE needle\n");
    press_keys(e, "<C-f>needle");
    ROW(e, LAST, "Find: needle                                                              1 of 4");
    AT(e, 0, 2);
    press_keys(e, "<C-t>");
    ROW(e, LAST, "Find: needle                                                              1 of 2");
    press_keys(e, "<C-t>");
    ROW(e, LAST, "Find: needle                                                              1 of 4");
    press_keys(e, "<Esc><C-f>Needle");
    ROW(e, LAST, "Find: Needle                                                              1 of 1");
    AT(e, 1, 2);
    press_keys(e, "<C-t>");
    ROW(e, LAST, "Find: Needle                                                              1 of 4");
    press_keys(e, "<Esc><C-f><C-k><C-Space>n");
    ROW(e, LAST, "Find: ^@n                                                                 1 of 1");
    stop_editor(e);

    e = START("x\n");
    press_keys(e, "<F3>");
    CHECK_STRING(e->message, "Nothing to search for yet: Ctrl+F");
    press_keys(e, "<C-f><Enter><Down><Up><Enter>");
    CHECK_NUMBER(e->question, ASK_FIND);
    press_keys(e, "<Backspace><Delete><Left><Right><F7><C-b><Esc>");
    CHECK_NUMBER(e->question, ASK_NOTHING);
    stop_editor(e);

    /* From the cursor, not from the first line. */
    e = START("one\ntwo\none\n");
    press_keys(e, "<Down><C-f>one");
    editor_prepare(e);
    AT(e, 2, 0);
    stop_editor(e);
}

/* The numbers that are kept from match to match are those of counting. */
static void test_match_numbers(void)
{
    struct random r = {4};
    int round;

    for (round = 0; round < 300 && !failures; round++) {
        char text[60];
        struct editor *e;
        size_t i, number;
        for (i = 0; i < sizeof text; i++)
            text[i] = "aaab\n"[random_below(&r, 5)];
        e = start_editor(text, sizeof text, NULL);
        doc_go(&e->doc, (struct pos){e->doc.text.count / 2, 0});
        press_keys(e, round % 2 ? "<C-f>aa" : "<C-f>ab");
        for (i = 0; i < 60; i++) {
            press_keys(e, random_below(&r, 5) < 3 ? "<Down>" : "<Up>");
            if (!e->match_found)
                break;
            CHECK_NUMBER(finder_count(&e->finder, &e->doc.text, e->match, &number), e->match_count);
            CHECK_NUMBER(e->match_number, number);
        }
        stop_editor(e);
    }
}

static void test_replace(void)
{
    struct editor *e;

    KEYS("foo bar foo\n", "<C-r>foo<Enter>foofoo<Enter>a", "foofoo bar foofoo\n");
    KEYS("aaaa\n", "<C-r>aa<Enter>b<Enter>a", "bb\n");
    KEYS("aaaaa\n", "<Right><Right><Right><C-r>aa<Enter>b<Enter>a", "bab\n");
    KEYS("a a a\n", "<C-r>a<Enter>b<Enter>yny", "b a b\n");
    KEYS("a a a\n", "<Right><C-r>a<Enter>aa<Enter>yyy", "aa aa aa\n");
    KEYS("a a a\n", "<Right><C-r>a<Enter>aa<Enter>nny", "aa a a\n");
    KEYS("a a a\n", "<Right><C-r>a<Enter><Enter>yyy", "  \n");
    KEYS("a a\nb a\n", "<C-r>a<Enter>x<Enter>ya", "x x\nb x\n");
    KEYS("a a\nb a\n", "<Down><C-r>a<Enter>x<Enter>na", "x x\nb a\n");
    KEYS("a a\nb a\n", "<Down><C-r>a<Enter>x<Enter>yq", "a a\nb x\n");
    KEYS("A a\n", "<C-r>A<Enter>x<Enter>a", "x a\n");
    KEYS("A a\n", "<C-r>a<Enter>x<Enter>a", "x x\n");
    KEYS("a\nb\n", "<C-r>a<Enter>x<Enter>a<C-z>", "a\nb\n");
    KEYS("caf\xc3\xa9\n", "<C-r>\xc3\xa9<Enter>e<Enter>a", "cafe\n");

    e = START("abc\n");
    press_keys(e, "<C-r>x<Enter>y<Enter>");
    CHECK_STRING(e->message, "not found");
    CHECK_NUMBER(e->question, ASK_NOTHING);
    CHECK(!doc_changed(&e->doc));
    press_keys(e, "<C-r><Enter>");
    CHECK_STRING(e->message, "Nothing to replace");
    press_keys(e, "<C-r>b<Enter><Esc>");
    CHECK_NUMBER(e->question, ASK_NOTHING);
    press_keys(e, "<C-r>b<Enter>x<Enter><Up><F9>z<C-c>");
    CHECK_STRING(e->message, "Replaced 0 matches");
    CHECK_TEXT(&e->doc, "abc\n");
    press_keys(e, "<C-r>b<Enter>x<Enter>");
    ROW(e, LAST, "Replace this one?  y yes, n no, a all, q quit");
    COLOURS(e, 0, ".C..");
    press_keys(e, "y");
    CHECK_STRING(e->message, "Replaced 1 match");
    stop_editor(e);
}

/* Many ways through the matches give the same as thinking about each match once. */
static void test_replace_random(void)
{
    struct random r = {9};
    int round;

    for (round = 0; round < 20000 && !failures; round++) {
        char text[24], what[3], with[4], wanted[200] = "", keys[200], got_keys[40] = "";
        size_t n = 1 + random_below(&r, 14), w = 1 + random_below(&r, 2), v = random_below(&r, 4);
        size_t i, start = 0, at, k = 0;
        bool chosen[24] = {false};
        struct editor *e;
        for (i = 0; i < n; i++)
            text[i] = "ab-"[random_below(&r, 3)];
        text[n] = '\0';
        for (i = 0; i < w; i++)
            what[i] = "ab"[random_below(&r, 2)];
        what[w] = '\0';
        for (i = 0; i < v; i++)
            with[i] = "ab"[random_below(&r, 2)];
        with[v] = '\0';
        start = random_below(&r, n + 1);
        /* First the matches from the cursor on, then those in front of it that do not touch the
         * first of them. */
        size_t first = SIZE_MAX;
        for (at = start; at + w <= n;) {
            if (memcmp(text + at, what, w) != 0) {
                at++;
                continue;
            }
            if (first == SIZE_MAX)
                first = at;
            chosen[at] = random_below(&r, 2);
            got_keys[k++] = chosen[at] ? 'y' : 'n';
            at += w;
        }
        for (at = 0; at < start && at + w <= n && (first == SIZE_MAX || at + w <= first);) {
            if (memcmp(text + at, what, w) != 0) {
                at++;
                continue;
            }
            chosen[at] = random_below(&r, 2);
            got_keys[k++] = chosen[at] ? 'y' : 'n';
            at += w;
        }
        got_keys[k] = '\0';
        for (i = 0, k = 0; i < n;) {
            if (chosen[i]) {
                memcpy(wanted + k, with, v);
                k += v;
                i += w;
            } else {
                wanted[k++] = text[i++];
            }
        }
        wanted[k] = '\0';
        e = start_editor(text, n, NULL);
        doc_go(&e->doc, (struct pos){0, start});
        snprintf(keys, sizeof keys, "<C-r>%s<Enter>%s<Enter>%s", what, with, got_keys);
        press_keys(e, keys);
        check_text(__FILE__, __LINE__, &e->doc, wanted, k);
        CHECK_NUMBER(e->question, ASK_NOTHING);
        if (failures)
            printf("text %s, cursor %zu, keys %s\n", text, start, keys);
        stop_editor(e);
    }
}

static void test_input(void)
{
    struct editor *e = START("a\n");
    char keys[1200] = "<C-f>";
    size_t i;

    /* 1000 characters and more; the cursor stays visible. */
    for (i = 0; i < 1000; i++)
        strcat(keys, "z");
    press_keys(e, keys);
    CHECK_NUMBER(e->input.len, 1000);
    press_keys(e, "END");
    CHECK(strstr(row_of(screen_text(e), LAST), "zzzEND") != NULL);
    press_keys(e, "<Home>1<Right><Right>2<Left><Left><Delete><Backspace>");
    CHECK(strncmp(e->input.s, "12zzz", 5) == 0);
    CHECK(strncmp(row_of(screen_text(e), LAST), "Find: 12zzz", 11) == 0);
    press_keys(e, "<End><Backspace>");
    CHECK(strstr(row_of(screen_text(e), LAST), "zzzEN ") != NULL);
    press_keys(e, "<Esc>");
    CHECK_TEXT(&e->doc, "a\n");

    /* unknown keys, pieces of sequences, characters byte by byte */
    press_keys(e, "<C-g><F5><Insert><bytes 1b5b32 7e><C-b><A-x>1<bytes 1b5b 31353b357e>2");
    ROW(e, LAST, "Go to line: 12");
    press_keys(e, "<Esc><C-f><bytes e6bc a2><Left><bytes c3a9>");
    ROW(e, LAST, "Find: \xc3\xa9\xe6\xbc\xa2                                              "
                 "                not found");
    press_keys(e, "<End><Backspace><Backspace><C-c>");
    CHECK_NUMBER(e->question, ASK_NOTHING);

    /* the earlier answers */
    press_keys(e, "<C-g>1<Enter><C-g>1:2<Enter><C-g><Up>");
    ROW(e, LAST, "Go to line: 1:2");
    press_keys(e, "<Up>");
    ROW(e, LAST, "Go to line: 1");
    press_keys(e, "<Up><Down>");
    ROW(e, LAST, "Go to line: 1:2");
    press_keys(e, "<Down>");
    ROW(e, LAST, "Go to line:");
    press_keys(e, "<Down><Esc>");

    /* a question survives a new size, a paste gives its first line */
    press_keys(e, "<C-g>1<resize 10x40><resize 24x80><paste>2\n3</paste>");
    ROW(e, LAST, "Go to line: 12");
    press_keys(e, "<Esc>");
    for (i = 0; i < 100; i++) {
        snprintf(keys, sizeof keys, "<C-g>%zu<Enter>", i + 1);
        press_keys(e, keys);
    }
    press_keys(e, "<C-g>");
    for (i = 0; i < 100; i++)
        press_keys(e, "<Up>");
    ROW(e, LAST, "Go to line: 71");
    stop_editor(e);
}

static void test_quit(void)
{
    struct editor *e = START("a\n");

    press_keys(e, "<C-q>");
    CHECK(e->finished);
    stop_editor(e);

    e = START("a\n");
    press_keys(e, "x<C-q>");
    CHECK(!e->finished);
    ROW(e, LAST, "Unsaved changes:  s save, d discard, Esc cancel");
    press_keys(e, "<F5><Up>zny"); /* only the keys that are shown do something */
    CHECK(!e->finished && e->question == ASK_QUIT);
    press_keys(e, "<Esc>");
    CHECK(!e->finished && e->question == ASK_NOTHING);
    press_keys(e, "<C-q><C-q>");
    CHECK(!e->finished);
    ROW(e, LAST, "Unsaved changes:  Ctrl+Q again discards them, s save, Esc cancel");
    press_keys(e, "<C-q>");
    CHECK(e->finished);
    stop_editor(e);

    e = START("a\n");
    press_keys(e, "x<C-q><C-q><Esc><C-q><C-q>");
    CHECK(!e->finished);
    press_keys(e, "d");
    CHECK(e->finished);
    stop_editor(e);

    e = START("a\n");
    press_keys(e, "x<Backspace><C-q>");
    CHECK(!e->finished); /* the text is the same, but it was changed */
    press_keys(e, "<Esc><C-z><C-z><C-q>");
    CHECK(e->finished);
    stop_editor(e);

    e = START("");
    press_keys(e, "x<C-q>s");
    ROW(e, LAST, "Save as:");
    press_keys(e, "<Esc>");
    CHECK(!e->finished);
    CHECK_TEXT(&e->doc, "x\n");
    press_keys(e, "<C-s><Enter>");
    CHECK_STRING(e->message, "Not saved: no name given");
    stop_editor(e);
}

static void test_messages(void)
{
    struct editor *e = START("a\n");

    CHECK_NUMBER(editor_tick(e, 100000), -1); /* stays until a key is pressed */
    CHECK(e->message[0] != '\0');
    press_keys(e, "<Right>");
    CHECK(e->message[0] != '\0');
    CHECK_NUMBER(editor_tick(e, 500), 1500);
    press_keys(e, "<wait 2500><Left>");
    CHECK(e->message[0] == '\0');
    press_keys(e, "<C-z>");
    CHECK_STRING(e->message, "Nothing to undo");
    press_keys(e, "<C-y>");
    CHECK_STRING(e->message, "Nothing to redo");
    press_keys(e, "<C-c>");
    CHECK_STRING(e->message, "Copied the line");
    stop_editor(e);
}

static void test_read_only(void)
{
    static const char keys[] = "a<Enter><Tab><Delete><C-x><C-v><C-k><C-r><C-z><paste>x</paste>"
                               "<Backspace><S-Tab>\xc3\xa9<C-j>";
    struct editor *e = START("abc\n");

    e->options.read_only = true;
    press_keys(e, "<C-c>");
    press_keys(e, keys);
    CHECK_TEXT(&e->doc, "abc\n");
    CHECK_NUMBER(e->question, ASK_NOTHING);
    CHECK_STRING(e->message, "Opened read-only: the text cannot be changed");
    press_keys(e, "<C-s>");
    CHECK_STRING(e->message, "Opened read-only: nothing can be saved");
    press_keys(e, "<C-o>");
    CHECK_NUMBER(e->question, ASK_NOTHING);
    press_keys(e, "<C-f>c<Tab>");
    AT(e, 0, 2);
    press_keys(e, "<C-q>");
    CHECK(e->finished);
    stop_editor(e);
}

/* Every key without a function leaves the text alone, with every combination of modifiers. */
static void test_unknown_keys(void)
{
    struct editor *e = START("abc\n");
    int mods, key;

    for (mods = 0; mods < 8; mods++) {
        for (key = KEY_NONE; key <= KEY_LAST; key++) {
            struct event event = {EVENT_KEY, key | mods << 24, NULL, 0, false, 0, 0};
            int base = event.key;
            if (base == KEY_ENTER || base == KEY_TAB || base == KEY_BACKSPACE ||
                base == KEY_DELETE || base == (KEY_TAB | KEY_SHIFT))
                continue;
            editor_event(e, &event, 0);
            CHECK(!doc_changed(&e->doc));
            e->help = false;
            e->question = ASK_NOTHING;
        }
        for (key = 0; mods >= 2 && key < 0x180; key++) {
            struct event event = {EVENT_KEY, key | mods << 24, NULL, 0, false, 0, 0};
            if (mods == 4 && key < 0x80 && strchr("jvxhkryzq", key) && key)
                continue;
            editor_event(e, &event, 0);
            CHECK(!doc_changed(&e->doc) && !e->finished);
            e->help = false;
            e->question = ASK_NOTHING;
        }
    }
    CHECK_TEXT(&e->doc, "abc\n");
    stop_editor(e);
}

static void test_osc52(void)
{
    struct editor *e = START("abc\n");

    press_keys(e, "<C-c>");
    CHECK(!e->send_clip);
    e->options.osc52 = true;
    press_keys(e, "<S-Right><C-c>");
    CHECK(e->send_clip && e->doc.clip_len == 1);
    stop_editor(e);
}

static void test_scrolling(void)
{
    struct editor *e = START("0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n16\n17\n18\n19\n");

    editor_resize(e, 7, 40); /* five rows of text */
    press_keys(e, "<PageDown>");
    ROW(e, 0, "5");
    AT(e, 5, 0);
    press_keys(e, "<PageDown><PageDown>");
    ROW(e, 0, "15");
    AT(e, 15, 0);
    press_keys(e, "<PageDown>");
    ROW(e, 0, "15");
    AT(e, 19, 0);
    press_keys(e, "<PageDown>");
    AT(e, 19, 0);
    press_keys(e, "<PageUp>");
    ROW(e, 0, "10");
    AT(e, 14, 0);
    press_keys(e, "<C-Home>");
    ROW(e, 0, "0");
    press_keys(e, "<Down><Down><Down><Down><Down>");
    ROW(e, 0, "1");
    press_keys(e, "<C-End><C-a><Delete>");
    ROW(e, 0, "");
    ROW(e, 1, "~");
    stop_editor(e);
}

/* Comments that begin or end above the view colour it at once, also after lines are joined. */
static void test_colours(void)
{
    struct editor *e = start_editor("a\n*/ int x;\nint y;\n", 18, "c");

    COLOURS(e, 1, "...ttt");
    press_keys(e, "/*");
    COLOURS(e, 0, "ccc.");
    COLOURS(e, 1, "cc.ttt");
    press_keys(e, "<Down><Home><Delete>");
    COLOURS(e, 1, "cccccccc");
    COLOURS(e, 2, "cccccc");
    press_keys(e, "<C-Home><Delete>");
    COLOURS(e, 1, "..ttt...");
    COLOURS(e, 2, "ttt...");
    stop_editor(e);
}

static void test_help_keys_exist(void)
{
    struct editor *e = START("");

    press_keys(e, "<bytes 1b5b5b41 78>x");
    CHECK_TEXT(&e->doc, "x\n");
    CHECK(!e->help);
    stop_editor(e);
}

int main(void)
{
    test_find();
    test_match_numbers();
    test_replace();
    test_replace_random();
    test_input();
    test_quit();
    test_messages();
    test_read_only();
    test_unknown_keys();
    test_osc52();
    test_scrolling();
    test_colours();
    test_help_keys_exist();
    return finish("editor");
}
