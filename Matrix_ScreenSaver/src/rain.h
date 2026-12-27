/*
 * The rain: lines of random characters that fall down the columns.
 *
 * Every column has a random generator of its own, and lines are not cut to the
 * window. The window only decides which part of the rain is visible: a small
 * picture is the upper left corner of a larger one with the same seed.
 */
#ifndef RAIN_H
#define RAIN_H

#include "picture.h"
#include "random.h"

#include <stdbool.h>
#include <stdint.h>

/* A chance of 100 percent, in billionths of a percent. */
#define RAIN_ALWAYS UINT64_C(100000000000)

struct rain_rules {
    int shortest, longest;  /* length of a line, both included */
    int gap;                /* least number of free rows between two lines */
    uint64_t rate;          /* chance to start per picture and free column */
    uint32_t glyphs;        /* characters are the glyphs 1 to this number */
    struct colour colour;
    int variance;
    enum palette palette;
};

/* A line. Its head is in row `picture - start`, counted from 0. */
struct drop {
    uint64_t start;       /* number of the picture with the head in the first row */
    uint64_t characters;  /* start of the random numbers for its characters */
    int length;
    ink head, body, tail;
};

struct column {
    struct random random;
    uint64_t open;        /* first picture in which the next line may start */
    /* The lines from the oldest and lowest to the newest, in a ring. */
    struct drop *drops;
    uint32_t oldest, count, room;
};

struct rain {
    struct rain_rules rules;
    uint64_t seed;
    uint64_t pictures;    /* calculated up to now; the current one is the last */
    int rows;             /* lines are kept until they have left this many rows */
    int columns;
    struct column *column;
};

void rain_start(struct rain *rain, const struct rain_rules *rules, uint64_t seed);

/* Makes the rain at least this large. It never becomes smaller, so that a window
 * that shrinks and grows again finds its columns as if nothing had happened.
 * False if memory runs out. */
bool rain_cover(struct rain *rain, int columns, int rows);

/* Calculates the next picture. False if memory runs out. */
bool rain_step(struct rain *rain);

/* Fills a picture of any size up to the covered one. */
void rain_draw(const struct rain *rain, struct picture *picture);

void rain_free(struct rain *rain);

#endif
