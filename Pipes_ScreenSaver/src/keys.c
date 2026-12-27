#include "keys.h"

#define ESC 0x1B
#define BELL 0x07

/* Numbers of the marks around pasted text, "ESC [ 200 ~" and "ESC [ 201 ~". */
#define PASTE_BEGINS 200
#define PASTE_ENDS 201

static int report(const struct keys *keys, int key)
{
    return keys->pasting ? KEY_NOTHING : key;
}

static int plain(struct keys *keys, unsigned char byte)
{
    if (byte == ESC) {
        keys->state = KEYS_ESCAPE;
        return KEY_NOTHING;
    }
    /* Must work even if the mark for the end of a pasted text got lost. */
    if (byte == KEY_CONTROL_C)
        return KEY_CONTROL_C;
    if (byte == 0 || byte > 127)
        return report(keys, KEY_OTHER);
    return report(keys, byte);
}

static int after_escape(struct keys *keys, unsigned char byte)
{
    switch (byte) {
    case ESC: /* the Escape key twice, or an arrow key with Alt */
        keys->state = KEYS_ESCAPE;
        return KEY_NOTHING;
    case '[':
        keys->state = KEYS_SEQUENCE;
        keys->silent = false;
        keys->parameter = -1;
        keys->complete = false;
        return KEY_NOTHING;
    case 'O':
        keys->state = KEYS_FUNCTION;
        return KEY_NOTHING;
    case ']':
    case 'P':
    case 'X':
    case '^':
    case '_':
        keys->state = KEYS_STRING;
        keys->silent = false;
        return KEY_NOTHING;
    default:
        break;
    }
    keys->state = KEYS_PLAIN;
    /* Another key with Alt. That can be Enter or a letter with Ctrl as well, so a
     * control character does not mean that Escape was pressed before it. */
    return byte == KEY_CONTROL_C ? KEY_CONTROL_C : report(keys, KEY_OTHER);
}

static int in_sequence(struct keys *keys, unsigned char byte)
{
    if (byte >= '0' && byte <= '9') {
        if (!keys->complete && keys->parameter < 1000)
            keys->parameter = (keys->parameter < 0 ? 0 : 10 * keys->parameter) + (byte - '0');
        return KEY_NOTHING;
    }
    if (byte == ';' || byte == ':') {
        keys->complete = true;
        return KEY_NOTHING;
    }
    if (byte >= '<' && byte <= '?') {
        keys->silent = true; /* only reports have one of these marks */
        return KEY_NOTHING;
    }
    /* rxvt ends the function keys with Shift by a dollar sign. In reports it stands
     * in front of the last byte, like the other characters of this range. */
    if (byte == '$' && !keys->silent && keys->parameter >= 0) {
        keys->state = KEYS_PLAIN;
        return report(keys, KEY_OTHER);
    }
    if (byte >= ' ' && byte <= '/')
        return KEY_NOTHING;
    /* The Linux console sends ESC [ [ A to E for F1 to F5. */
    if (byte == '[' && !keys->silent && keys->parameter < 0) {
        keys->state = KEYS_FUNCTION;
        return KEY_NOTHING;
    }

    keys->state = KEYS_PLAIN;
    if (byte < '@' || byte > '~')
        return plain(keys, byte); /* no sequence at all */

    if (byte == '~' && keys->parameter == PASTE_BEGINS) {
        keys->pasting = true;
        return KEY_NOTHING;
    }
    if (byte == '~' && keys->parameter == PASTE_ENDS) {
        keys->pasting = false;
        return KEY_NOTHING;
    }
    if (byte == 'M' && !keys->silent) {
        if (keys->parameter < 0) {
            keys->state = KEYS_MOUSE;
            keys->missing = 3;
        }
        return KEY_NOTHING;
    }
    /* I and O: the window got or lost the focus. */
    if (keys->silent || ((byte == 'I' || byte == 'O') && keys->parameter < 0))
        return KEY_NOTHING;
    return report(keys, KEY_OTHER);
}

int keys_byte(struct keys *keys, unsigned char byte)
{
    switch (keys->state) {
    case KEYS_ESCAPE:
        return after_escape(keys, byte);
    case KEYS_SEQUENCE:
        return in_sequence(keys, byte);
    case KEYS_FUNCTION:
        /* With Shift, Alt or Ctrl a number can stand in front of the letter. F2 has
         * the letter Q, which must not be taken for a key of its own. */
        if ((byte >= '0' && byte <= '9') || byte == ';')
            return KEY_NOTHING;
        keys->state = KEYS_PLAIN;
        if (byte < ' ')
            return plain(keys, byte);
        return report(keys, KEY_OTHER);
    case KEYS_STRING:
        if (byte == ESC) {
            keys->state = KEYS_STRING_END;
        } else if (byte == BELL) {
            keys->state = KEYS_PLAIN;
        } else if (byte == KEY_CONTROL_C) {
            keys->state = KEYS_PLAIN;
            return KEY_CONTROL_C;
        }
        keys->silent = true;
        return KEY_NOTHING;
    case KEYS_STRING_END:
        if (byte != '\\')
            return after_escape(keys, byte);
        keys->state = KEYS_PLAIN;
        return KEY_NOTHING;
    case KEYS_MOUSE:
        if (byte < ' ') {
            keys->state = KEYS_PLAIN;
            return plain(keys, byte); /* a report has no such bytes */
        }
        if (--keys->missing == 0)
            keys->state = KEYS_PLAIN;
        return KEY_NOTHING;
    case KEYS_PLAIN:
        break;
    }
    return plain(keys, byte);
}

bool keys_undecided(const struct keys *keys)
{
    return keys->state != KEYS_PLAIN;
}

int keys_give_up(struct keys *keys)
{
    enum keys_state state = keys->state;

    keys->state = KEYS_PLAIN;
    if (state == KEYS_ESCAPE)
        return report(keys, KEY_ESCAPE);
    /* Without anything after them, the characters that begin a sequence are keys
     * with Alt. */
    if (state == KEYS_FUNCTION || (state == KEYS_STRING && !keys->silent)
        || (state == KEYS_SEQUENCE && !keys->silent && keys->parameter < 0))
        return report(keys, KEY_OTHER);
    return KEY_NOTHING;
}
