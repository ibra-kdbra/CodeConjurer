/* Shows a scene on the terminal until somebody or something ends it. */
#ifndef PLAYER_H
#define PLAYER_H

#include "scene.h"

#include <stdbool.h>
#include <stdint.h>

/* Limits of the time between two pictures, in milliseconds. */
#define DELAY_LEAST 1
#define DELAY_MOST 10000

struct player_rules {
    uint64_t delay;  /* milliseconds between two pictures */
    uint64_t frames; /* end after so many pictures; 0: no limit */
    uint64_t time;   /* end after so many nanoseconds; 0: no limit */
    bool any_key;    /* every key ends the program */
    bool bold;
};

/* What the keys + and - make of a delay: a fifth less or a quarter more, within
 * the limits. */
uint64_t player_faster(uint64_t delay);
uint64_t player_slower(uint64_t delay);

/* Returns the exit status of the program. Does not return if a signal ends it. */
int player_run(const struct scene *scene, const struct glyph *glyphs, const struct player_rules *rules);

#endif
