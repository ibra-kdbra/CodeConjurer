/*
 * Finds key presses in the bytes that a terminal sends.
 *
 * An arrow key, a mouse report or a pasted text arrives as a longer sequence
 * that starts with the byte of the Escape key. The same byte in front of another
 * key means that Alt was held down. Whether it is the Escape key itself is known
 * only after a while without a further byte. The caller measures that time.
 */
#ifndef KEYS_H
#define KEYS_H

#include <stdbool.h>

enum {
    KEY_NOTHING = 0,
    /* 1 to 127 are the characters themselves */
    KEY_CONTROL_C = 3,
    KEY_CONTROL_Z = 26,
    KEY_ESCAPE = 27,
    KEY_OTHER = 256 /* arrow and function keys, letters with Alt, letters beyond ASCII */
};

enum keys_state {
    KEYS_PLAIN,
    KEYS_ESCAPE,   /* after ESC */
    KEYS_SEQUENCE, /* after ESC [ */
    KEYS_FUNCTION, /* after ESC O or ESC [ [ */
    KEYS_STRING,   /* a text that the terminal sends as an answer to a question */
    KEYS_STRING_END, /* after ESC in such a text */
    KEYS_MOUSE     /* the three bytes at the end of an old mouse report */
};

struct keys {
    enum keys_state state;
    bool pasting;    /* inside of pasted text */
    bool silent;     /* the sequence is a report, not a key */
    int parameter;   /* first number of a sequence, -1 without one */
    bool complete;   /* no more digits of the first number can follow */
    int missing;     /* bytes that a mouse report still needs */
};

/* Takes one byte and returns the key that it completes, or KEY_NOTHING. */
int keys_byte(struct keys *keys, unsigned char byte);

/* True if a sequence has begun and further bytes decide what it is. */
bool keys_undecided(const struct keys *keys);

/* No further byte came in time: returns the key that is left. */
int keys_give_up(struct keys *keys);

#endif
