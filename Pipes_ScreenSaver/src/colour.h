/* Colours, and how to ask a terminal for them. */
#ifndef COLOUR_H
#define COLOUR_H

#include "random.h"
#include "text.h"

#include <stdbool.h>
#include <stdint.h>

struct colour {
    uint8_t red, green, blue;
};

enum palette {
    PALETTE_NONE,  /* no colours at all */
    PALETTE_16,    /* the eight basic colours and their bright forms */
    PALETTE_256,   /* the indexed colours 16 to 255 */
    PALETTE_24BIT  /* red, green and blue as they are */
};

/*
 * What a terminal is told to write with: a colour in the form that the palette
 * needs. 0 is the terminal's own colour. Two colours that look the same on the
 * terminal have the same ink, and then nothing has to be sent.
 */
typedef uint32_t ink;

/* The eight names in the order of the terminal's numbers. */
#define COLOUR_NAMES 8
extern const char *const colour_names[COLOUR_NAMES];
struct colour colour_named(int number);

/* Reads a name or six hexadecimal digits. */
bool colour_read(const char *text, struct colour *colour);

/* Moves each channel by up to `variance` in both directions, within 0 to 255. */
struct colour colour_vary(struct colour base, int variance, struct random *random);

/* A strong colour of any hue, dark enough for a white background and bright enough
 * for a black one: the contrast to both is at least 3 to 1. The nearest colour of a
 * small palette can have less. */
struct colour colour_strong(struct random *random);

/* Decides from the values of NO_COLOR, TERM and COLORTERM; each may be NULL. */
enum palette palette_guess(const char *no_color, const char *term, const char *colorterm);

ink colour_ink(struct colour colour, enum palette palette);

/* Appends the control sequence that switches to an ink. */
void ink_select(ink wanted, struct text *text);

#endif
