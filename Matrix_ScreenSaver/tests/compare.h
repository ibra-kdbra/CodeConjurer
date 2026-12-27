/* Compares the screen of a terminal with a calculated picture. */
#ifndef COMPARE_H
#define COMPARE_H

#include "picture.h"
#include "screen.h"

/* The first `columns` columns are compared, in characters, colours and bold.
 * With `report`, the first difference is written to standard output. */
bool screen_shows(const struct screen *screen, const struct picture *picture, int columns,
                  const struct glyph *glyphs, bool bold, bool report);

bool same_picture(const struct picture *a, const struct picture *b);

/* A copy of the same size or another one. */
void copy_picture(struct picture *to, const struct picture *from);

#endif
