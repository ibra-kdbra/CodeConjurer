/* The characters that pipes are drawn with. */
#ifndef STYLE_H
#define STYLE_H

#include "picture.h"

/* A place in a pipe is open on some of its four sides. Clockwise, so that a turn
 * to the right is one step forward. */
enum direction { UP, RIGHT, DOWN, LEFT };

/* The set of open sides is also the number of the glyph; 0 is the empty place. */
#define OPEN(direction) (1u << (direction))
#define SIDE_SETS 16

enum style { STYLE_HEAVY, STYLE_LIGHT, STYLE_ROUND, STYLE_DOUBLE, STYLE_ASCII };

/* False if the name is unknown. */
bool style_name(const char *name, enum style *style);

/* The glyphs of a style for all sets of open sides, in UTF-8. */
const struct glyph *style_glyphs(enum style style);

/* True if the locale writes characters as UTF-8. */
bool locale_is_utf8(void);

#endif
