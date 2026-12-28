/* The picture of the window in memory, and the way from one picture to the next on a terminal. */
#ifndef MOJAN_SCREEN_H
#define MOJAN_SCREEN_H

#include "editor.h"

#include <stdio.h>

enum mark { MARK_NONE, MARK_SELECTED, MARK_MATCH, MARK_CURRENT };

struct cell {
    uint32_t glyph; /* a character, or a place in `pool` with GLYPH_POOL added */
    uint8_t width;  /* 0: covered by the wide character to the left */
    uint8_t face;
    uint8_t mark;
};
#define GLYPH_POOL 0x80000000u

struct screen {
    int rows, cols;
    struct cell *cells;
    size_t cell_room;
    char *pool; /* characters with combining marks: a length byte and the UTF-8 text */
    size_t pool_len, pool_room;
    int cursor_row, cursor_col;
    uint8_t *faces; /* work space for one line */
    size_t faces_room;
};

/* Larger windows are used up to this size. */
#define SCREEN_ROWS_MAX 1000
#define SCREEN_COLS_MAX 4000

/* False without memory; the screen stays usable with its old size. */
bool screen_resize(struct screen *s, int rows, int cols);
void screen_free(struct screen *s);
void screen_draw(struct screen *s, struct editor *e);

/* Writes the picture as text, one line for each row without blanks at the end. */
bool screen_print_text(const struct screen *s, FILE *file);
/* One letter for each column: k keyword, t type, n number and so on. */
bool screen_print_colours(const struct screen *s, FILE *file);

enum colour_mode { COLOUR_NEVER, COLOUR_16, COLOUR_256, COLOUR_FULL };

/* Bytes for the terminal. */
struct output {
    char *s;
    size_t len, room;
    bool failed;
};
void output_add(struct output *o, const char *s, size_t n);

/* What has to be sent to get from the picture `old` to `fresh`; `old` may be NULL, which stands
 * for a screen with unknown content. */
void screen_update(struct output *o, const struct screen *old, const struct screen *fresh,
                   enum colour_mode mode);
/* The numbers that switch on the look of a cell, for the tests. */
const char *screen_look(enum colour_mode mode, enum face face, enum mark mark, char out[64]);

#endif
