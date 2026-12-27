#include "keys.h"

#include <string.h>

enum { CONTROL_C = 3, ESCAPE = 27, DELETE = 127 };

const char default_keys[] = "jkl pq";

const char *keymap_set(KeyMap *map, const char *keys)
{
    if (strlen(keys) != CLASSIC_KEYS)
        return "needs exactly six characters: left, turn, right, drop, pause, end";
    for (int i = 0; i < CLASSIC_KEYS; i++) {
        if (keys[i] < ' ' || keys[i] >= DELETE)
            return "may only contain letters, digits, signs and the blank of the ASCII set";
        if (strchr(keys + i + 1, keys[i]) != NULL)
            return "contains a key twice";
    }
    memcpy(map->classic, keys, CLASSIC_KEYS + 1);
    return NULL;
}

static Key find_exactly(const KeyMap *map, unsigned char byte)
{
    static const Key meaning[CLASSIC_KEYS] = {
        KEY_LEFT, KEY_TURN_LEFT, KEY_RIGHT, KEY_DROP, KEY_PAUSE, KEY_END};
    for (int i = 0; i < CLASSIC_KEYS; i++)
        if ((unsigned char)map->classic[i] == byte)
            return meaning[i];
    switch (byte) {
    case 'a':
        return KEY_LEFT;
    case 'd':
        return KEY_RIGHT;
    case 'z':
        return KEY_TURN_LEFT;
    case 'x':
        return KEY_TURN_RIGHT;
    case 's':
        return KEY_DOWN;
    case 'c':
        return KEY_HOLD;
    case '?':
    case 'h':
        return KEY_HELP;
    case CONTROL_C:
        return KEY_END;
    default:
        return KEY_UNKNOWN;
    }
}

Key keymap_find(const KeyMap *map, unsigned char byte)
{
    const Key key = find_exactly(map, byte);
    if (key == KEY_UNKNOWN && byte >= 'A' && byte <= 'Z')
        return find_exactly(map, (unsigned char)(byte - 'A' + 'a')); /* caps lock */
    return key;
}

char keymap_help(const KeyMap *map)
{
    return keymap_find(map, '?') == KEY_HELP ? '?' : keymap_find(map, 'h') == KEY_HELP ? 'h' : '\0';
}

static Key arrow(unsigned char byte)
{
    switch (byte) {
    case 'A':
        return KEY_TURN_RIGHT;
    case 'B':
        return KEY_DOWN;
    case 'C':
        return KEY_RIGHT;
    case 'D':
        return KEY_LEFT;
    default:
        return KEY_UNKNOWN;
    }
}

/* A byte that starts something new, whatever came before. */
static Key begin(KeyReader *reader, const KeyMap *map, unsigned char byte)
{
    if (byte == ESCAPE) {
        reader->state = AFTER_ESCAPE;
        return KEY_NONE;
    }
    reader->state = AT_START;
    return keymap_find(map, byte);
}

Key keyreader_feed(KeyReader *reader, const KeyMap *map, unsigned char byte)
{
    switch (reader->state) {
    case AT_START:
        break;
    case AFTER_ESCAPE:
        if (byte == '[' || byte == 'O') {
            reader->state = byte == '[' ? IN_SEQUENCE : AFTER_SHIFT_THREE;
            return KEY_NONE;
        }
        break; /* the Escape stood alone; this byte is a key of its own */
    case IN_SEQUENCE:
        if (byte == '[') {
            reader->state = ONE_BYTE_MORE; /* F1 to F5 of the Linux console: Escape [ [ and a letter */
            return KEY_NONE;
        }
        if (byte >= 0x20 && byte <= 0x3F)
            return KEY_NONE; /* parameters, for example of Shift and an arrow */
        if (byte >= 0x40 && byte <= 0x7E) {
            reader->state = AT_START;
            return arrow(byte);
        }
        break;
    case AFTER_SHIFT_THREE:
        if (byte >= '0' && byte <= '9')
            return KEY_NONE; /* some terminals put Shift and Ctrl here */
        if (byte >= 0x40 && byte <= 0x7E) {
            reader->state = AT_START;
            return arrow(byte); /* small letters are the keys of the number block */
        }
        break;
    case ONE_BYTE_MORE:
        if (byte >= 0x20 && byte <= 0x7E) {
            reader->state = AT_START;
            return KEY_UNKNOWN;
        }
        break;
    }
    return begin(reader, map, byte);
}

bool keyreader_waiting(const KeyReader *reader)
{
    return reader->state != AT_START;
}

void keyreader_give_up(KeyReader *reader)
{
    reader->state = AT_START;
}
