/* Turns the bytes that a terminal sends into keys. */
#ifndef MOJAN_KEYS_H
#define MOJAN_KEYS_H

#include "platform.h"

/* A key is a character, or one of these, plus the modifiers. */
enum {
    KEY_NONE = 0x200000,
    KEY_ENTER, KEY_TAB, KEY_BACKSPACE, KEY_ESCAPE,
    KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
    KEY_HOME, KEY_END, KEY_PAGE_UP, KEY_PAGE_DOWN, KEY_INSERT, KEY_DELETE,
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11,
    KEY_F12,
    KEY_LAST,

    KEY_SHIFT = 1 << 24,
    KEY_ALT = 1 << 25,
    KEY_CTRL = 1 << 26,
    KEY_MODIFIERS = KEY_SHIFT | KEY_ALT | KEY_CTRL
};

enum event_kind {
    EVENT_KEY,
    EVENT_PASTE,   /* text between the marks of a paste */
    EVENT_REPORT   /* the terminal told where its cursor is */
};

struct event {
    enum event_kind kind;
    int key;
    const char *text; /* valid until the decoder is used again */
    size_t len;
    bool cut;         /* memory was short: the paste is incomplete */
    int row, col;     /* starting at 1 */
};

struct decoder {
    enum {
        AT_START, AFTER_ESC, AFTER_CSI, AFTER_SS3, IN_CONSOLE_KEY, IN_OSC, IN_OSC_ESC, IN_PASTE
    } state;
    char seq[32];      /* parameters of the sequence that is being read */
    size_t seq_len;
    bool seq_long;     /* more came than `seq` can hold: the sequence is ignored */
    char utf8[4];
    size_t utf8_len, utf8_need;
    char *paste;
    size_t paste_len, paste_room;
    bool paste_failed;
    bool alt;
    bool expects_report;
};

void decoder_init(struct decoder *d);
void decoder_free(struct decoder *d);
/* Takes one byte. True if `e` was filled in. */
bool decoder_feed(struct decoder *d, unsigned char byte, struct event *e);
/* Milliseconds after which decoder_timeout() should be called if nothing arrives; -1 if the
 * decoder is not waiting for anything. */
int decoder_wait(const struct decoder *d);
/* The rest of a sequence did not come. */
bool decoder_timeout(struct decoder *d, struct event *e);

/* Name of a key as it is written in the help, for example "Ctrl+S". */
void key_name(int key, char out[32]);

#endif
