#include "screen.h"

#include <stdio.h>
#include <string.h>

/* Text of limited length. SCREEN_TEXT has room for the worst case, every glyph with its own place and style:
 * 80 * 24 * (10 + 9 + 1) bytes. */
typedef struct {
    char *begin;
    size_t length;
} Text;

static void add(Text *text, const char *more)
{
    const size_t length = strlen(more);
    if (text->length + length < SCREEN_TEXT) {
        memcpy(text->begin + text->length, more, length + 1);
        text->length += length;
    }
}

static const char *style_sequence(unsigned char style)
{
    /* Black letters on the colour of the piece. */
    static const char *const sequences[] = {
        [STYLE_PLAIN] = "\033[0m",      [PIECE_I] = "\033[0;30;46m", [PIECE_O] = "\033[0;30;43m",
        [PIECE_T] = "\033[0;30;45m",    [PIECE_S] = "\033[0;30;42m", [PIECE_Z] = "\033[0;30;41m",
        [PIECE_J] = "\033[0;37;44m",    [PIECE_L] = "\033[0;30;47m", [STYLE_STRONG] = "\033[0;1m",
        [STYLE_FULL_ROW] = "\033[0;7m",
    };
    return sequences[style];
}

void screen_forget(Screen *screen)
{
    screen->known = false;
}

size_t screen_update(Screen *screen, const Picture *picture, int columns, int rows, char buffer[SCREEN_TEXT])
{
    Text text = {buffer, 0};
    buffer[0] = '\0';
    const int left = columns > picture->width ? (columns - picture->width) / 2 : 0;
    const int top = rows > picture->height ? (rows - picture->height) / 2 : 0;
    if (!screen->known || screen->left != left || screen->top != top || screen->shown.width != picture->width
        || screen->shown.height != picture->height) {
        add(&text, screen->colours ? "\033[0m\033[2J" : "\033[2J");
        screen->left = left;
        screen->top = top;
        for (int y = 0; y < FULL_HEIGHT; y++)
            for (int x = 0; x < FULL_WIDTH; x++)
                screen->shown.glyphs[y][x] = (Glyph){' ', STYLE_PLAIN};
        screen->shown.width = picture->width;
        screen->shown.height = picture->height;
        screen->known = true;
    }

    unsigned char style = STYLE_PLAIN;
    int cursor_x = -1, cursor_y = -1;
    for (int y = 0; y < picture->height; y++) {
        for (int x = 0; x < picture->width; x++) {
            Glyph wanted = picture->glyphs[y][x];
            if (!screen->colours)
                wanted.style = STYLE_PLAIN;
            Glyph *shown = &screen->shown.glyphs[y][x];
            if (shown->sign == wanted.sign && shown->style == wanted.style)
                continue;
            if (cursor_x != x || cursor_y != y) {
                char place[32];
                snprintf(place, sizeof place, "\033[%d;%dH", top + y + 1, left + x + 1);
                add(&text, place);
            }
            if (wanted.style != style) {
                add(&text, style_sequence(wanted.style));
                style = wanted.style;
            }
            const char sign[2] = {wanted.sign, '\0'};
            add(&text, sign);
            cursor_x = x + 1;
            cursor_y = y;
            *shown = wanted;
        }
    }
    if (style != STYLE_PLAIN)
        add(&text, style_sequence(STYLE_PLAIN));
    return text.length;
}
