/* Calculates what the program has to show for a command line, with the same
 * parts that the program is made of. */
#ifndef FORECAST_H
#define FORECAST_H

#include "screen.h"

#include "characters.h"
#include "options.h"
#include "rain.h"

struct forecast {
    struct options options;
    struct characters characters;
    struct rain rain;
    struct picture picture; /* of the last step */
    struct picture before;
    bool failed;            /* the screen has shown something else */
};

void forecast_start(struct forecast *forecast, const char *arguments, enum palette palette,
                    int columns, int rows);
void forecast_free(struct forecast *forecast);

/* A new size, at once. */
void forecast_window(struct forecast *forecast, int columns, int rows);
void forecast_step(struct forecast *forecast);

/* For screen.on_picture: the screen has to show the next picture that is
 * different from the one before. Pictures without a difference are not sent. */
void forecast_check(struct screen *screen, void *forecast);

/* Steps until the picture is on the screen; false after `most` steps. Compares
 * the first `columns` columns. */
bool forecast_find(struct forecast *forecast, const struct screen *screen, int columns, int most);

#endif
