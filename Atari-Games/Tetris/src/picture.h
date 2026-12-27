/* What the player sees, as a rectangle of characters with a style each. */
#ifndef TETRIS_PICTURE_H
#define TETRIS_PICTURE_H

#include "keys.h"
#include "rules.h"

enum { FULL_WIDTH = 80, FULL_HEIGHT = 24, COMPACT_WIDTH = 36, COMPACT_HEIGHT = 21 };

typedef enum {
    STYLE_PLAIN = 0,
    /* 1 to 7 are the pieces, with the numbers of the type Piece */
    STYLE_STRONG = 8,
    STYLE_FULL_ROW = 9
} Style;

typedef struct {
    char sign;
    unsigned char style;
} Glyph;

typedef struct {
    int width, height; /* what is in use, at most FULL_WIDTH and FULL_HEIGHT */
    Glyph glyphs[FULL_HEIGHT][FULL_WIDTH];
} Picture;

typedef enum { MODE_PLAY, MODE_PAUSE, MODE_HELP } Mode;

/* Everything that decides what the picture looks like. */
typedef struct {
    const Game *game;
    const KeyMap *keys;
    Mode mode;
    bool letters;    /* pieces as letters instead of blocks */
    long long best;  /* the best result so far, 0 if there is none */
} View;

/* True if a terminal of this size can show the board. */
bool picture_possible(int columns, int rows);

/* Draws for a terminal of this size: the full layout, the compact one, or a request for more room. */
void picture_draw(Picture *picture, const View *view, int columns, int rows);

/* The two characters that show a cell of a piece. */
const char *piece_text(Piece piece, bool letters);
char piece_letter(Piece piece);

#endif
