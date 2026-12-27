/* A picture made of characters: what the terminal is meant to show. */
#ifndef PICTURE_H
#define PICTURE_H

#include "colour.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The bytes of one character in the encoding of the terminal. */
struct glyph {
    char bytes[7];
    uint8_t size;
};

/* A place. Glyph 0 is the empty one, the others are numbered by a table that
 * belongs to the program. An empty place has ink 0. */
struct cell {
    uint32_t glyph;
    ink ink;
};

struct picture {
    int columns, rows;
    struct cell *cells;
};

/* Gives the picture a new size and empties it. False if memory runs out; the
 * picture is then unchanged. */
bool picture_resize(struct picture *picture, int columns, int rows);
void picture_clear(struct picture *picture);
void picture_free(struct picture *picture);

/* Columns and rows count from 0 here. */
static inline struct cell *picture_at(const struct picture *picture, int column, int row)
{
    return &picture->cells[(size_t)row * (size_t)picture->columns + (size_t)column];
}

static inline size_t picture_places(const struct picture *picture)
{
    return (size_t)picture->rows * (size_t)picture->columns;
}

/*
 * Appends the picture as lines of text. Without `attributes` these are only the
 * characters; with them, colours and bold are included, and each line ends with
 * a reset.
 */
void picture_text(const struct picture *picture, const struct glyph *glyphs, bool attributes,
                  bool bold, struct text *text);

#endif
