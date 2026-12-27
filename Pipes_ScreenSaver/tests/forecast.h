/* Calculates what the program has to show for a command line, with the same
 * parts that the program is made of. */
#ifndef FORECAST_H
#define FORECAST_H

#include "screen.h"

#include "options.h"
#include "plumbing.h"

struct forecast {
    struct options options;
    const struct glyph *glyphs;
    struct plumbing plumbing; /* with the current picture */
    struct picture before;
    uint64_t pictures;        /* up to now, without the ones of --warmup */
    bool failed;              /* the screen has shown something else */
};

/* `automatic` is the style without --style. */
void forecast_start(struct forecast *forecast, const char *arguments, enum style automatic,
                    enum palette palette, int columns, int rows);
void forecast_free(struct forecast *forecast);

/* A new size: the next step begins a round. */
void forecast_window(struct forecast *forecast, int columns, int rows);
void forecast_step(struct forecast *forecast);

/* For screen.on_picture: the screen has to show the next picture that is
 * different from the one before. Pictures without a difference are not sent. */
void forecast_check(struct screen *screen, void *forecast);

/* Steps until the picture is on the screen; false after `most` steps. */
bool forecast_find(struct forecast *forecast, const struct screen *screen, int most);

/* The same for a screen whose round is not known: tries the first `rounds` ones,
 * with `most` steps in each. */
bool forecast_search(struct forecast *forecast, const struct screen *screen, int rounds, int most);

#endif
