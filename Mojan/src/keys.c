#include "keys.h"

#include "mem.h"
#include "utf8.h"

#include <stdio.h>
#include <string.h>

#define ESCAPE_WAIT 50
#define SEQUENCE_WAIT 500
#define PASTE_WAIT 10000

void decoder_init(struct decoder *d)
{
    memset(d, 0, sizeof *d);
}

void decoder_free(struct decoder *d)
{
    mem_free(d->paste);
    memset(d, 0, sizeof *d);
}

static bool give(struct event *e, int key)
{
    memset(e, 0, sizeof *e);
    e->kind = EVENT_KEY;
    e->key = key;
    return key != KEY_NONE;
}

/* Key of a single control byte. */
static int control_key(unsigned char c)
{
    switch (c) {
    case '\t': return KEY_TAB;
    case '\r': return KEY_ENTER;
    case 0x7f: return KEY_BACKSPACE;
    case 0x00: return KEY_CTRL | ' ';
    case 0x1c: return KEY_CTRL | '\\';
    case 0x1d: return KEY_CTRL | ']';
    case 0x1e: return KEY_CTRL | '^';
    case 0x1f: return KEY_CTRL | '_';
    default: return KEY_CTRL | (c + 'a' - 1);
    }
}

/* Key for a character code in the sequences that carry one. */
static int coded_key(int code, int mods)
{
    if (code == 13)
        return KEY_ENTER | mods;
    if (code == 9)
        return KEY_TAB | mods;
    if (code == 27)
        return KEY_ESCAPE | mods;
    if (code == 127 || code == 8)
        return KEY_BACKSPACE | mods;
    if (code < 32 || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff) ||
        cp_width((uint32_t)code) < 0)
        return KEY_NONE;
    if (mods & (KEY_CTRL | KEY_ALT))
        return code >= 'A' && code <= 'Z' ? (code + 32) | mods | KEY_SHIFT : code | mods;
    return code;
}

/* Reads up to `max` numbers separated by ';' or ':' and returns how many there are. */
static int numbers(const char *s, size_t n, int out[], int max)
{
    int count = 0;
    size_t i;

    for (i = 0; i < (size_t)max; i++)
        out[i] = 0;
    if (n == 0)
        return 0;
    for (i = 0; i < n; i++) {
        if (s[i] >= '0' && s[i] <= '9') {
            if (count < max && out[count] < 100000000)
                out[count] = out[count] * 10 + (s[i] - '0');
        } else {
            count++;
        }
    }
    return count + 1;
}

/* Modifiers are sent as 1 plus a sum of 1 shift, 2 alt, 4 ctrl and 8 meta. */
static int modifiers(int n)
{
    int mods = 0;

    if (n < 2 || n > 256)
        return 0;
    n--;
    if (n & 1)
        mods |= KEY_SHIFT;
    if (n & (2 | 8))
        mods |= KEY_ALT;
    if (n & 4)
        mods |= KEY_CTRL;
    return mods;
}

static int letter_key(char c)
{
    switch (c) {
    case 'A': return KEY_UP;
    case 'B': return KEY_DOWN;
    case 'C': return KEY_RIGHT;
    case 'D': return KEY_LEFT;
    case 'H': return KEY_HOME;
    case 'F': return KEY_END;
    case 'P': return KEY_F1;
    case 'Q': return KEY_F2;
    case 'R': return KEY_F3;
    case 'S': return KEY_F4;
    case 'M': return KEY_ENTER;
    default: return KEY_NONE;
    }
}

static int tilde_key(int n)
{
    static const int from_eleven[] = {
        KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_NONE, KEY_F6, KEY_F7, KEY_F8, KEY_F9,
        KEY_F10, KEY_NONE, KEY_F11, KEY_F12,
        /* the Linux console and screen send F13 to F20 for shift and F1 to F8 */
        KEY_F1 | KEY_SHIFT, KEY_F2 | KEY_SHIFT, KEY_NONE, KEY_F3 | KEY_SHIFT, KEY_F4 | KEY_SHIFT,
        KEY_NONE, KEY_F5 | KEY_SHIFT, KEY_F6 | KEY_SHIFT, KEY_F7 | KEY_SHIFT, KEY_F8 | KEY_SHIFT,
    };

    switch (n) {
    case 1: case 7: return KEY_HOME;
    case 2: return KEY_INSERT;
    case 3: return KEY_DELETE;
    case 4: case 8: return KEY_END;
    case 5: return KEY_PAGE_UP;
    case 6: return KEY_PAGE_DOWN;
    default: break;
    }
    if (n >= 11 && n < 11 + (int)(sizeof from_eleven / sizeof from_eleven[0]))
        return from_eleven[n - 11];
    return KEY_NONE;
}

static bool end_paste(struct decoder *d, struct event *e)
{
    memset(e, 0, sizeof *e);
    e->kind = EVENT_PASTE;
    e->text = d->paste;
    e->len = d->paste_len;
    e->cut = d->paste_failed;
    d->state = AT_START;
    return true;
}

static bool start_paste(struct decoder *d)
{
    /* The text of the last paste was needed until now. */
    mem_free(d->paste);
    d->paste = NULL;
    d->paste_len = d->paste_room = 0;
    d->paste_failed = false;
    d->state = IN_PASTE;
    return false;
}

static bool finish_csi(struct decoder *d, char final, struct event *e)
{
    int v[4], count, mods, key;

    d->state = AT_START;
    if (d->seq_long)
        return false;
    if (d->seq_len && (d->seq[0] < '0' || d->seq[0] > ';'))
        return false; /* private sequences: answers to questions that were not asked */
    count = numbers(d->seq, d->seq_len, v, 4);
    mods = count > 1 ? modifiers(v[1]) : 0;
    switch (final) {
    case '~':
        if (v[0] == 200)
            return start_paste(d);
        if (v[0] == 27 && count >= 3)
            return give(e, coded_key(v[2], modifiers(v[1])));
        key = tilde_key(v[0]);
        break;
    case 'u': key = v[0] ? coded_key(v[0], mods) : KEY_NONE; return give(e, key);
    case '^': key = tilde_key(v[0]); mods = KEY_CTRL; break;   /* rxvt */
    case '$': key = tilde_key(v[0]); mods = KEY_SHIFT; break;  /* rxvt */
    case '@': key = tilde_key(v[0]); mods = KEY_CTRL | KEY_SHIFT; break;
    case 'Z': key = KEY_TAB; mods |= KEY_SHIFT; break;
    case 'a': key = KEY_UP; mods = KEY_SHIFT; break;
    case 'b': key = KEY_DOWN; mods = KEY_SHIFT; break;
    case 'c': key = KEY_RIGHT; mods = KEY_SHIFT; break;
    case 'd': key = KEY_LEFT; mods = KEY_SHIFT; break;
    case 'R':
        /* Shift+F3 looks like the position in row 1. */
        if (count == 2 && (d->expects_report || v[0] != 1)) {
            memset(e, 0, sizeof *e);
            e->kind = EVENT_REPORT;
            e->row = v[0];
            e->col = v[1];
            d->expects_report = false;
            return true;
        }
        key = KEY_F3;
        break;
    default: key = letter_key(final); break;
    }
    return key != KEY_NONE && give(e, key | mods);
}

static bool feed_paste(struct decoder *d, unsigned char byte, struct event *e)
{
    static const char mark[] = "\033[201~";
    size_t n = sizeof mark - 1;

    if (!d->paste_failed && !mem_reserve(&d->paste, &d->paste_room, d->paste_len + 1, 1)) {
        /* Read on without keeping it, or the rest would be taken for keys. */
        d->paste_failed = true;
        if (d->paste_len > n) {
            memmove(d->paste, d->paste + d->paste_len - n, n);
            d->paste_len = n;
        }
    }
    if (d->paste_failed && d->paste_room == 0) {
        /* Not even a few bytes: look for the mark in the buffer for sequences. */
        if (d->seq_len == n) {
            memmove(d->seq, d->seq + 1, n - 1);
            d->seq_len--;
        }
        d->seq[d->seq_len++] = (char)byte;
        if (d->seq_len == n && memcmp(d->seq, mark, n) == 0)
            return end_paste(d, e);
        return false;
    }
    if (d->paste_len == d->paste_room) {
        memmove(d->paste, d->paste + 1, d->paste_len - 1);
        d->paste_len--;
    }
    d->paste[d->paste_len++] = (char)byte;
    if (byte != '~' || d->paste_len < n || memcmp(d->paste + d->paste_len - n, mark, n) != 0)
        return false;
    d->paste_len -= n;
    if (d->paste_failed)
        d->paste_len = 0;
    return end_paste(d, e);
}

static bool feed_start(struct decoder *d, unsigned char byte, struct event *e)
{
    int alt = d->alt ? KEY_ALT : 0;
    uint32_t cp;

    if (d->utf8_len) {
        if ((byte & 0xc0) == 0x80) {
            d->utf8[d->utf8_len++] = (char)byte;
            if (d->utf8_len < d->utf8_need)
                return false;
            d->alt = false;
            byte = 0;
            if (utf8_decode(d->utf8, d->utf8_len, &cp) != d->utf8_len)
                byte = 1;
            d->utf8_len = 0;
            return byte == 0 && cp >= 0xa0 && give(e, (int)cp | alt);
        }
        /* The character was cut off; the byte after it counts. */
        d->utf8_len = 0;
        alt = 0;
    }
    if (byte >= 0x80) {
        if (byte >= 0xc2 && byte <= 0xf4) {
            d->utf8[0] = (char)byte;
            d->utf8_len = 1;
            d->utf8_need = byte < 0xe0 ? 2 : byte < 0xf0 ? 3 : 4;
        } else {
            d->alt = false;
        }
        return false;
    }
    d->alt = false;
    if (byte == 0x1b) {
        d->state = AFTER_ESC;
        return false;
    }
    if (byte < 0x20 || byte == 0x7f) {
        int key = control_key(byte);
        if (alt && key == KEY_TAB)
            alt = KEY_SHIFT; /* what the Linux console sends for Shift+Tab */
        return give(e, key | alt);
    }
    if (alt && byte >= 'A' && byte <= 'Z')
        return give(e, (byte + 32) | alt | KEY_SHIFT);
    return give(e, byte | alt);
}

bool decoder_feed(struct decoder *d, unsigned char byte, struct event *e)
{
    int v[2], count, key;

    switch (d->state) {
    case AT_START:
        return feed_start(d, byte, e);
    case AFTER_ESC:
        d->seq_len = 0;
        d->seq_long = false;
        switch (byte) {
        case '[': d->state = AFTER_CSI; return false;
        case 'O': d->state = AFTER_SS3; return false;
        case ']': case 'P': case '^': case '_': case 'X': d->state = IN_OSC; return false;
        case 0x1b: return give(e, KEY_ESCAPE); /* and the second one may start a sequence */
        default: break;
        }
        d->state = AT_START;
        d->alt = true;
        return feed_start(d, byte, e);
    case AFTER_CSI:
        if (byte == 0x1b) {
            d->state = AFTER_ESC; /* the sequence was broken off */
            return false;
        }
        if (byte < 0x20 || byte > 0x7e)
            return false; /* no part of a sequence */
        if (byte == '[' && d->seq_len == 0 && !d->seq_long) {
            d->state = IN_CONSOLE_KEY;
            return false;
        }
        if (byte >= 0x40)
            return finish_csi(d, (char)byte, e);
        if (byte == '$' && d->seq_len && d->seq[0] >= '0' && d->seq[0] <= '9' &&
            !memchr(d->seq, ';', d->seq_len))
            return finish_csi(d, '$', e);
        if (d->seq_len < sizeof d->seq)
            d->seq[d->seq_len++] = (char)byte;
        else
            d->seq_long = true;
        return false;
    case IN_CONSOLE_KEY:
        if (byte == 0x1b) {
            d->state = AFTER_ESC;
            return false;
        }
        d->state = AT_START;
        return byte >= 'A' && byte <= 'E' && give(e, KEY_F1 + (byte - 'A'));
    case AFTER_SS3:
        if (byte == 0x1b) {
            d->state = AFTER_ESC;
            return false;
        }
        if ((byte >= '0' && byte <= '9') || byte == ';') {
            if (d->seq_len < sizeof d->seq)
                d->seq[d->seq_len++] = (char)byte;
            return false;
        }
        d->state = AT_START;
        if (byte >= 'a' && byte <= 'd') /* rxvt */
            return give(e, letter_key((char)(byte - 32)) | KEY_CTRL);
        key = letter_key((char)byte);
        count = numbers(d->seq, d->seq_len, v, 2);
        if (count)
            key |= modifiers(v[count > 1 ? 1 : 0]);
        return (key & ~KEY_MODIFIERS) != KEY_NONE && give(e, key);
    case IN_OSC:
        d->seq_len = 1; /* it really is a string */
        if (byte == 0x1b)
            d->state = IN_OSC_ESC;
        else if (byte == 0x07 || byte == 0x18 || byte == 0x1a)
            d->state = AT_START;
        return false;
    case IN_OSC_ESC:
        if (byte == '\\') {
            d->state = AT_START;
            return false;
        }
        d->state = AFTER_ESC;
        return decoder_feed(d, byte, e);
    case IN_PASTE:
        return feed_paste(d, byte, e);
    }
    return false;
}

int decoder_wait(const struct decoder *d)
{
    if (d->state == IN_PASTE)
        return PASTE_WAIT;
    if (d->state == AFTER_ESC)
        return ESCAPE_WAIT;
    /* Alt and ] looks like the start of a string. What is typed then must not vanish in it; the
     * strings that a terminal sends come in one piece. */
    if (d->state == IN_OSC && d->seq_len == 0)
        return ESCAPE_WAIT;
    return d->state != AT_START || d->utf8_len ? SEQUENCE_WAIT : -1;
}

bool decoder_timeout(struct decoder *d, struct event *e)
{
    int state = d->state;
    size_t len = d->seq_len;

    d->state = AT_START;
    d->utf8_len = 0;
    d->alt = false;
    switch (state) {
    case AFTER_ESC: return give(e, KEY_ESCAPE);
    case AFTER_CSI: return len == 0 && give(e, KEY_ALT | '[');
    case AFTER_SS3: return len == 0 && give(e, KEY_ALT | KEY_SHIFT | 'o');
    case IN_PASTE: return end_paste(d, e);
    default: return false;
    }
}

void key_name(int key, char out[32])
{
    static const char *const names[] = {
        "", "Enter", "Tab", "Backspace", "Esc", "Up", "Down", "Left", "Right", "Home", "End",
        "Page Up", "Page Down", "Insert", "Delete",
    };
    int base = key & ~KEY_MODIFIERS;
    char name[8] = "";
    const char *text = name;

    if (base >= KEY_F1 && base <= KEY_F12)
        snprintf(name, sizeof name, "F%d", base - KEY_F1 + 1);
    else if (base >= KEY_NONE && base < KEY_F1)
        text = names[base - KEY_NONE];
    else if (base == ' ')
        text = "Space";
    else
        name[utf8_encode((uint32_t)(base >= 'a' && base <= 'z' ? base - 32 : base), name)] = '\0';
    snprintf(out, 32, "%s%s%s%s", key & KEY_CTRL ? "Ctrl+" : "", key & KEY_ALT ? "Alt+" : "",
             key & KEY_SHIFT ? "Shift+" : "", text);
}
