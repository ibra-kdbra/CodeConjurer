/*
 * A model of a terminal's screen: takes the bytes that a program sends and keeps
 * what a person would see. It knows only the control sequences that the program
 * may use, and counts everything else as a fault: unknown sequences, places
 * outside the window, characters outside the other screen, and characters that
 * would make a terminal scroll.
 */
#ifndef SCREEN_H
#define SCREEN_H

#include <stdbool.h>
#include <stddef.h>

struct place {
    char text[5];    /* one character as UTF-8 */
    char colour[20]; /* parameters of the colour, as in "38;5;12"; empty: none */
    bool bold;
};

struct screen {
    int columns, rows;
    int next_columns, next_rows; /* valid from the next clearing of the screen */
    struct place *places;

    int column, row;             /* of the cursor, from 0 */
    char colour[20];
    bool bold;

    bool other;                  /* the alternate screen is shown */
    bool cursor_visible;
    bool wraps;
    bool marks_pastes;
    bool in_picture;
    bool changing;               /* the size changes too often to know the valid one:
                                    places outside are not a fault */

    long pictures;               /* finished ones */
    long clearings;
    long colour_sequences;
    size_t bytes;

    void (*on_picture)(struct screen *screen, void *data);
    void *data;

    int faults;
    char first_fault[200];

    char sequence[64];           /* the unfinished sequence or character */
    size_t sequence_size;
};

void screen_start(struct screen *screen, int columns, int rows);
void screen_free(struct screen *screen);

/* The window has a new size. A program learns that a little later, so the old
 * size stays valid until it clears the screen. */
void screen_resize(struct screen *screen, int columns, int rows);

void screen_write(struct screen *screen, const char *bytes, size_t size);

const struct place *screen_at(const struct screen *screen, int column, int row);

#endif
