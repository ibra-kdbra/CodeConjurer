/*
 * Turns pictures into bytes for the terminal. The painter remembers what the
 * terminal shows, and sends only the places that are different.
 */
#ifndef PAINTER_H
#define PAINTER_H

#include "picture.h"

struct painter {
    const struct glyph *glyphs;
    bool bold;
    struct picture shown;
    uint64_t *changes, *sorted; /* room for one entry per place */
    ink pen;                    /* the ink the terminal writes with */
    int column, row;            /* the place of the cursor; -1: unknown */
};

/* Starts with an empty screen of this size, whatever was there before.
 * Appends the bytes for it. False if memory runs out. */
bool painter_clear(struct painter *painter, int columns, int rows, struct text *text);

/* Appends what changes the screen into the picture, which must have the size of
 * the screen. Appends nothing if there is no difference. */
void painter_paint(struct painter *painter, const struct picture *picture, struct text *text);

void painter_free(struct painter *painter);

#endif
