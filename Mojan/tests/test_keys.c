/* From bytes to keys. */
#include "support.h"

#include "keys.h"

#include <stdlib.h>
#include <string.h>

#define MODS(shift, alt, ctrl)                                                                     \
    (((shift) ? KEY_SHIFT : 0) | ((alt) ? KEY_ALT : 0) | ((ctrl) ? KEY_CTRL : 0))

/* Feeds all bytes and then lets time pass. Returns the number of events. */
static int feed(const char *s, size_t n, struct event *out, int max)
{
    struct decoder d;
    struct event e;
    int count = 0;
    size_t i;

    decoder_init(&d);
    for (i = 0; i < n; i++)
        if (decoder_feed(&d, (unsigned char)s[i], &e) && count < max)
            out[count++] = e;
    while (decoder_wait(&d) >= 0)
        if (decoder_timeout(&d, &e) && count < max)
            out[count++] = e;
    decoder_free(&d);
    return count;
}

static void check_key(const char *s, size_t n, int key)
{
    char more[64], again[128];
    struct event e[4];
    int count = feed(s, n, e, 4);
    size_t cut;

    if (key == KEY_NONE) {
        CHECK_NUMBER(count, 0);
    } else {
        CHECK_NUMBER(count, 1);
        if (count == 1 && (e[0].kind != EVENT_KEY || e[0].key != key)) {
            char got[32], wanted[32];
            key_name(e[0].key, got);
            key_name(key, wanted);
            printf("Esc%.*s gives %s, not %s\n", (int)n - 1, s + 1, got, wanted);
            failures++;
        }
    }
    /* A letter that follows at once is not lost. */
    memcpy(more, s, n);
    more[n] = 'x';
    count = feed(more, n + 1, e, 4);
    CHECK(count > 0 && e[count - 1].kind == EVENT_KEY && e[count - 1].key == 'x');
    CHECK_NUMBER(count, key == KEY_NONE ? 1 : 2);
    /* A sequence that is broken off anywhere and followed by a whole one never adds characters. */
    for (cut = 1; cut < n; cut++) {
        int i;
        memcpy(again, s, cut);
        memcpy(again + cut, s, n);
        count = feed(again, cut + n, e, 4);
        for (i = 0; i < count; i++)
            CHECK(e[i].kind != EVENT_KEY || e[i].key >= KEY_NONE);
    }
}
#define KEY(s, key) check_key(s, sizeof(s) - 1, key)

static void test_sequences(void)
{
    static const struct {
        char final;
        int key;
    } letters[] = {{'A', KEY_UP}, {'B', KEY_DOWN}, {'C', KEY_RIGHT}, {'D', KEY_LEFT},
                   {'H', KEY_HOME}, {'F', KEY_END}, {'P', KEY_F1}, {'Q', KEY_F2}, {'S', KEY_F4}};
    static const struct {
        int number, key;
    } tilde[] = {{1, KEY_HOME}, {2, KEY_INSERT}, {3, KEY_DELETE}, {4, KEY_END}, {5, KEY_PAGE_UP},
                 {6, KEY_PAGE_DOWN}, {7, KEY_HOME}, {8, KEY_END}, {11, KEY_F1}, {12, KEY_F2},
                 {13, KEY_F3}, {14, KEY_F4}, {15, KEY_F5}, {17, KEY_F6}, {18, KEY_F7}, {19, KEY_F8},
                 {20, KEY_F9}, {21, KEY_F10}, {23, KEY_F11}, {24, KEY_F12}, {99, KEY_NONE},
                 {0, KEY_NONE}, {2147483647, KEY_NONE}};
    char s[64];
    size_t i;
    int m;

    for (i = 0; i < sizeof letters / sizeof letters[0]; i++) {
        snprintf(s, sizeof s, "\033[%c", letters[i].final);
        check_key(s, strlen(s), letters[i].key);
        snprintf(s, sizeof s, "\033O%c", letters[i].final);
        check_key(s, strlen(s), letters[i].key);
        for (m = 1; m < 8; m++) {
            snprintf(s, sizeof s, "\033[1;%d%c", m + 1, letters[i].final);
            check_key(s, strlen(s), letters[i].key | MODS(m & 1, m & 2, m & 4));
        }
    }
    for (i = 0; i < sizeof tilde / sizeof tilde[0]; i++) {
        snprintf(s, sizeof s, "\033[%d~", tilde[i].number);
        check_key(s, strlen(s), tilde[i].key);
        for (m = 1; m < 8 && tilde[i].key != KEY_NONE; m++) {
            snprintf(s, sizeof s, "\033[%d;%d~", tilde[i].number, m + 1);
            check_key(s, strlen(s), tilde[i].key | MODS(m & 1, m & 2, m & 4));
        }
    }
    KEY("\033[[A", KEY_F1);
    KEY("\033[[E", KEY_F5);
    KEY("\033[25~", KEY_F1 | KEY_SHIFT);
    KEY("\033[Z", KEY_TAB | KEY_SHIFT);
    KEY("\033\t", KEY_TAB | KEY_SHIFT);
    KEY("\033[1;2R", KEY_F3 | KEY_SHIFT);
    KEY("\033OR", KEY_F3);
    KEY("\033[3^", KEY_DELETE | KEY_CTRL);
    KEY("\033[3$", KEY_DELETE | KEY_SHIFT);
    KEY("\033Oc", KEY_RIGHT | KEY_CTRL);
    KEY("\033[c", KEY_RIGHT | KEY_SHIFT);
    KEY("\033[97;5u", 'a' | KEY_CTRL);
    KEY("\033[13;2u", KEY_ENTER | KEY_SHIFT);
    KEY("\033[27;5;9~", KEY_TAB | KEY_CTRL);
    KEY("\033[?1;2c", KEY_NONE);
    KEY("\033[>0;276;0c", KEY_NONE);
    KEY("\033]11;rgb:0000/0000/0000\007", KEY_NONE);
    KEY("\033]11;rgb:0000/0000/0000\033\\", KEY_NONE);
    KEY("\033P1+r544e\033\\", KEY_NONE);
    KEY("\033[1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1;1m", KEY_NONE);
    KEY("\033z", 'z' | KEY_ALT);
}

static void test_plain(void)
{
    struct event e[8];
    int c;

    for (c = 0; c < 256; c++) {
        char s = (char)c;
        int count = feed(&s, 1, e, 8);
        if (c == 27)
            CHECK(count == 1 && e[0].key == KEY_ESCAPE);
        else if (c == 13)
            CHECK(count == 1 && e[0].key == KEY_ENTER);
        else if (c == 9)
            CHECK(count == 1 && e[0].key == KEY_TAB);
        else if (c == 127)
            CHECK(count == 1 && e[0].key == KEY_BACKSPACE);
        else if (c >= 1 && c <= 26)
            CHECK(count == 1 && e[0].key == (KEY_CTRL | ('a' + c - 1)));
        else if (c >= 32 && c < 127)
            CHECK(count == 1 && e[0].key == c);
        else if (c >= 128)
            CHECK_NUMBER(count, 0); /* no character */
    }
    CHECK(feed("\xe6\xbc\xa2", 3, e, 8) == 1 && e[0].key == 0x6f22);
    CHECK(feed("\xe6\xbcx", 3, e, 8) == 1 && e[0].key == 'x');
    CHECK(feed("\xe6\xe6\xbc\xa2", 4, e, 8) == 1 && e[0].key == 0x6f22);
    CHECK_NUMBER(feed("\xed\xa0\x80", 3, e, 8), 0);
    CHECK_NUMBER(feed("\xc2\x9b", 2, e, 8), 0);
    CHECK(feed("\033\033", 2, e, 8) == 2 && e[0].key == KEY_ESCAPE && e[1].key == KEY_ESCAPE);
    CHECK(feed("\033\033[A", 4, e, 8) == 2 && e[1].key == KEY_UP);
    CHECK(feed("\033[", 2, e, 8) == 1 && e[0].key == (KEY_ALT | '['));
}

static void test_waiting(void)
{
    struct decoder d;
    struct event e;
    size_t i;

    decoder_init(&d);
    CHECK_NUMBER(decoder_wait(&d), -1);
    CHECK(!decoder_feed(&d, 27, &e));
    CHECK(decoder_wait(&d) > 0 && decoder_wait(&d) <= 100);
    CHECK(decoder_timeout(&d, &e) && e.key == KEY_ESCAPE);
    CHECK_NUMBER(decoder_wait(&d), -1);
    CHECK(!decoder_timeout(&d, &e));
    /* Alt with one of these keys looks like the start of a string. Who types it by mistake gets the
     * next letters nevertheless; a real string has more time. */
    for (i = 0; i < 5; i++) {
        CHECK(!decoder_feed(&d, 27, &e) && !decoder_feed(&d, (unsigned char)"]P^_X"[i], &e));
        CHECK(decoder_wait(&d) > 0 && decoder_wait(&d) <= 100);
        decoder_timeout(&d, &e);
        CHECK(decoder_feed(&d, 'x', &e) && e.kind == EVENT_KEY && e.key == 'x');
        CHECK(!decoder_feed(&d, 27, &e) && !decoder_feed(&d, (unsigned char)"]P^_X"[i], &e));
        CHECK(!decoder_feed(&d, '1', &e) && decoder_wait(&d) >= 500);
        CHECK(!decoder_feed(&d, 7, &e) && decoder_wait(&d) < 0);
    }
    decoder_free(&d);
}

static void test_paste(void)
{
    static const char text[] = "a\033[A\033[200~\033[201x\r\n\t\0\xff";
    char s[100];
    struct decoder d;
    struct event e;
    size_t n = 0, i;
    int count = 0;

    memcpy(s, "\033[200~", 6);
    memcpy(s + 6, text, sizeof text - 1);
    n = 6 + sizeof text - 1;
    memcpy(s + n, "\033[201~", 6);
    n += 6;
    decoder_init(&d);
    for (i = 0; i < n; i++)
        if (decoder_feed(&d, (unsigned char)s[i], &e)) {
            count++;
            CHECK_NUMBER(i, n - 1);
            CHECK_NUMBER(e.kind, EVENT_PASTE);
            CHECK(!e.cut);
            CHECK_BYTES(e.text, e.len, text, sizeof text - 1);
        }
    CHECK_NUMBER(count, 1);
    CHECK(decoder_feed(&d, 'x', &e) && e.kind == EVENT_KEY && e.key == 'x');
    /* The end of a paste never came: it ends after a while, and the keys work again. */
    for (i = 0; i < 9; i++)
        CHECK(!decoder_feed(&d, (unsigned char)s[i], &e));
    CHECK(decoder_wait(&d) > 0);
    CHECK(decoder_timeout(&d, &e) && e.kind == EVENT_PASTE && e.len == 3);
    CHECK(decoder_feed(&d, 'x', &e) && e.key == 'x');
    decoder_free(&d);
}

static void test_report(void)
{
    struct decoder d;
    struct event e;
    const char *s = "\033[1;80R";

    decoder_init(&d);
    d.expects_report = true;
    while (*s && !decoder_feed(&d, (unsigned char)*s, &e))
        s++;
    CHECK(e.kind == EVENT_REPORT && e.row == 1 && e.col == 80);
    decoder_free(&d);
}

/* Any bytes give only valid keys, and afterwards ordinary letters work again. */
static void test_random(void)
{
    static const char common[] = "\033[[]O;:0123456789~ABCDHFRZu$^P\\\007x\xc3\xa9\xff?";
    struct random r = {7};
    struct decoder d;
    struct event e;
    int round;

    decoder_init(&d);
    for (round = 0; round < 1000000; round++) {
        unsigned char c = random_below(&r, 4)
                              ? (unsigned char)common[random_below(&r, sizeof common - 1)]
                              : (unsigned char)random_below(&r, 256);
        if (decoder_feed(&d, c, &e) && e.kind == EVENT_KEY) {
            int base = e.key & ~KEY_MODIFIERS;
            if (!(base > KEY_NONE && base < KEY_LAST) && !(base >= 32 && base < 0x110000)) {
                CHECK_NUMBER(e.key, -1);
                break;
            }
        }
        if (round % 1000 == 0) {
            while (decoder_wait(&d) >= 0)
                decoder_timeout(&d, &e);
            CHECK(decoder_feed(&d, 'q', &e) && e.kind == EVENT_KEY && e.key == 'q');
        }
    }
    decoder_free(&d);
}

static void test_names(void)
{
    char name[32];

    key_name(KEY_CTRL | 's', name);
    CHECK_STRING(name, "Ctrl+S");
    key_name(KEY_SHIFT | KEY_F3, name);
    CHECK_STRING(name, "Shift+F3");
    key_name(KEY_CTRL | KEY_ALT | KEY_SHIFT | KEY_PAGE_DOWN, name);
    CHECK_STRING(name, "Ctrl+Alt+Shift+Page Down");
    key_name(KEY_F12, name);
    CHECK_STRING(name, "F12");
}

int main(void)
{
    test_sequences();
    test_plain();
    test_waiting();
    test_paste();
    test_report();
    test_random();
    test_names();
    return finish("keys");
}
