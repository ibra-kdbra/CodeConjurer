#include "replay.h"

#include "mem.h"
#include "utf8.h"

#include <string.h>

/* Names of keys between < and >, after the modifiers C-, S- and A-. */
static const struct {
    const char *name;
    int key;
} names[] = {
    {"Enter", KEY_ENTER}, {"Tab", KEY_TAB}, {"Backspace", KEY_BACKSPACE}, {"BS", KEY_BACKSPACE},
    {"Esc", KEY_ESCAPE}, {"Up", KEY_UP}, {"Down", KEY_DOWN}, {"Left", KEY_LEFT},
    {"Right", KEY_RIGHT}, {"Home", KEY_HOME}, {"End", KEY_END}, {"PageUp", KEY_PAGE_UP},
    {"PageDown", KEY_PAGE_DOWN}, {"Insert", KEY_INSERT}, {"Delete", KEY_DELETE},
    {"Del", KEY_DELETE}, {"Space", ' '}, {"lt", '<'}, {"gt", '>'},
    {"F1", KEY_F1}, {"F2", KEY_F2}, {"F3", KEY_F3}, {"F4", KEY_F4}, {"F5", KEY_F5},
    {"F6", KEY_F6}, {"F7", KEY_F7}, {"F8", KEY_F8}, {"F9", KEY_F9}, {"F10", KEY_F10},
    {"F11", KEY_F11}, {"F12", KEY_F12},
};

struct replay {
    struct editor *e; /* NULL while the text is only checked */
    struct decoder decoder;
    int64_t now;
};

static void press(struct replay *r, int key)
{
    struct event event = {EVENT_KEY, key, NULL, 0, false, 0, 0};

    if (r->e && !r->e->finished) {
        r->now += 1;
        editor_event(r->e, &event, r->now);
        r->e->suspend = false;
    }
}

static bool same_text(const char *s, size_t n, const char *what)
{
    return strlen(what) == n && memcmp(s, what, n) == 0;
}

static int find_key(const char *s, size_t n)
{
    int mods = 0;
    size_t i;
    uint32_t cp;

    while (n > 2 && s[1] == '-') {
        if (s[0] == 'C')
            mods |= KEY_CTRL;
        else if (s[0] == 'S')
            mods |= KEY_SHIFT;
        else if (s[0] == 'A')
            mods |= KEY_ALT;
        else
            return KEY_NONE;
        s += 2;
        n -= 2;
    }
    for (i = 0; i < sizeof names / sizeof names[0]; i++)
        if (same_text(s, n, names[i].name))
            return names[i].key | mods;
    if (!mods || utf8_decode(s, n, &cp) != n)
        return KEY_NONE;
    return (int)(cp >= 'A' && cp <= 'Z' ? cp + 32 : cp) | mods;
}

/* Reads a number and what is behind it. */
static bool take_number(const char **s, const char *end, long max, long *out)
{
    const char *p = *s;

    *out = 0;
    while (p < end && *p >= '0' && *p <= '9' && *out <= max)
        *out = *out * 10 + (*p++ - '0');
    if (p == *s || *out > max)
        return false;
    *s = p;
    return true;
}

static int hex_digit(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* What stands between < and >. False if it means nothing. */
static bool command(struct replay *r, const char *s, size_t n)
{
    const char *end = s + n, *p;
    long rows, cols, ms;
    int key;

    if (n > 1 && s[0] == '#')
        return true; /* a remark */
    if (n > 7 && memcmp(s, "resize ", 7) == 0) {
        p = s + 7;
        if (!take_number(&p, end, SCREEN_ROWS_MAX, &rows) || p == end || *p++ != 'x' ||
            !take_number(&p, end, SCREEN_COLS_MAX, &cols) || p != end || !rows || !cols)
            return false;
        if (r->e)
            editor_resize(r->e, (int)rows, (int)cols);
        return true;
    }
    if (n > 5 && memcmp(s, "wait ", 5) == 0) {
        p = s + 5;
        if (!take_number(&p, end, 1000000000, &ms) || p != end)
            return false;
        r->now += ms;
        if (r->e)
            editor_tick(r->e, r->now);
        return true;
    }
    if (n > 6 && memcmp(s, "bytes ", 6) == 0) {
        for (p = s + 6; p < end; p += 2) {
            struct event event;
            int high, low;
            if (*p == ' ' && p + 1 < end)
                p++;
            high = hex_digit(*p);
            low = p + 1 < end ? hex_digit(p[1]) : -1;
            if (high < 0 || low < 0)
                return false;
            if (r->e && decoder_feed(&r->decoder, (unsigned char)(high * 16 + low), &event) &&
                !r->e->finished)
                editor_event(r->e, &event, ++r->now);
        }
        return true;
    }
    key = find_key(s, n);
    if (key == KEY_NONE)
        return false;
    press(r, key);
    return true;
}

static bool walk(struct replay *r, const char *keys, size_t n, struct replay_error *error)
{
    size_t i = 0, line = 1, start = 0;

    while (i < n) {
        uint32_t cp;
        size_t len = utf8_decode(keys + i, n - i, &cp);
        const char *problem = NULL;

        if (len == 0) {
            problem = "not valid UTF-8";
        } else if (cp == '\n' || cp == '\r') {
            if (cp == '\n') {
                line++;
                start = i + 1;
            }
        } else if (cp < 0x20 || cp == 0x7f) {
            problem = "control character; write <Tab>, <C-k> and so on";
        } else if (cp != '<') {
            press(r, (int)cp);
        } else if (n - i > 7 && memcmp(keys + i, "<paste>", 7) == 0) {
            size_t from = i + 7, to = from;
            while (n - to >= 8 && memcmp(keys + to, "</paste>", 8) != 0)
                to++;
            if (n - to < 8) {
                problem = "<paste> without </paste>";
            } else {
                struct event event = {EVENT_PASTE, 0, keys + from, to - from, false, 0, 0};
                if (r->e && !r->e->finished)
                    editor_event(r->e, &event, ++r->now);
                for (; i < to + 8; i++)
                    if (keys[i] == '\n') {
                        line++;
                        start = i + 1;
                    }
                continue;
            }
        } else {
            size_t to = i + 1;
            while (to < n && keys[to] != '>' && keys[to] != '\n')
                to++;
            if (to == n || keys[to] != '>')
                problem = "< without >; the character itself is written <lt>";
            else if (!command(r, keys + i + 1, to - i - 1))
                problem = "unknown name between < and >";
            len = to + 1 - i;
        }
        if (problem) {
            error->line = line;
            error->column = column_of(keys + start, i - start, i - start, 1) + 1;
            strcpy(error->what, problem);
            return false;
        }
        i += len;
    }
    return true;
}

bool replay_run(struct editor *e, const char *keys, size_t n, struct replay_error *error)
{
    struct replay r;
    struct event event;
    bool ok;

    memset(&r, 0, sizeof r);
    memset(error, 0, sizeof *error);
    decoder_init(&r.decoder);
    if (!walk(&r, keys, n, error))
        return false;
    r.e = e;
    r.now = 0;
    ok = walk(&r, keys, n, error);
    if (decoder_timeout(&r.decoder, &event) && !e->finished)
        editor_event(e, &event, r.now);
    decoder_free(&r.decoder);
    return ok;
}

static bool dump_text(const struct editor *e, FILE *file)
{
    struct content c = editor_content(e);
    size_t i;

    fputs(c.head, file);
    for (i = 0; i < c.text->count; i++) {
        const struct line *l = text_line(c.text, i);
        if (l->len)
            fwrite(l->s, 1, l->len, file);
    }
    fputs(c.tail, file);
    return true;
}

bool replay_dump(struct editor *e, enum dump what, FILE *file)
{
    struct screen screen;

    if (what == DUMP_TEXT) {
        dump_text(e, file);
    } else if (what != DUMP_NOTHING) {
        memset(&screen, 0, sizeof screen);
        while (!editor_prepare(e))
            ;
        if (!screen_resize(&screen, e->rows, e->cols))
            return false;
        screen_draw(&screen, e);
        if (what == DUMP_SCREEN)
            screen_print_text(&screen, file);
        else
            screen_print_colours(&screen, file);
        screen_free(&screen);
    }
    return fflush(file) == 0 && !ferror(file);
}
