/* From bytes of the terminal to keys of the game. */
#ifndef TETRIS_KEYS_H
#define TETRIS_KEYS_H

#include <stdbool.h>

typedef enum {
    KEY_NONE,    /* the byte is part of something longer */
    KEY_UNKNOWN, /* a key without a meaning */
    KEY_LEFT,
    KEY_TURN_LEFT,
    KEY_RIGHT,
    KEY_DROP,
    KEY_PAUSE,
    KEY_END,
    KEY_TURN_RIGHT,
    KEY_DOWN,
    KEY_HOLD,
    KEY_HELP
} Key;

enum { CLASSIC_KEYS = 6 };

/* The six keys that can be chosen, in the order left, turn, right, drop, pause, end. */
typedef struct {
    char classic[CLASSIC_KEYS + 1];
} KeyMap;

extern const char default_keys[];

/* Returns NULL, or a text that says what is wrong with the keys. */
const char *keymap_set(KeyMap *map, const char *keys);
Key keymap_find(const KeyMap *map, unsigned char byte);
/* The key that shows the help: ? or h, or '\0' if both were chosen for something else. */
char keymap_help(const KeyMap *map);

typedef struct {
    enum { AT_START, AFTER_ESCAPE, IN_SEQUENCE, AFTER_SHIFT_THREE, ONE_BYTE_MORE } state;
} KeyReader;

/* An arrow key arrives as several bytes, perhaps one at a time. Feed them one by one. */
Key keyreader_feed(KeyReader *reader, const KeyMap *map, unsigned char byte);

/* True while a sequence has begun. If nothing follows for ESCAPE_TIME, call keyreader_give_up(). */
bool keyreader_waiting(const KeyReader *reader);
void keyreader_give_up(KeyReader *reader);

enum { ESCAPE_TIME = 100000 /* microseconds */ };

#endif
