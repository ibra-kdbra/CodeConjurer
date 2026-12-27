#include "forecast.h"

#include "check.h"
#include "compare.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void forecast_window(struct forecast *forecast, int columns, int rows)
{
    if (!plumbing_resize(&forecast->plumbing, columns, rows))
        abort();
}

void forecast_start(struct forecast *forecast, const char *arguments, enum style automatic,
                    enum palette palette, int columns, int rows)
{
    char text[300], name[] = "pipes";
    char *values[40] = { name };
    int count = 1;
    struct problem problem = { "" };

    memset(forecast, 0, sizeof *forecast);
    (void)snprintf(text, sizeof text, "%s", arguments);
    for (char *word = strtok(text, " "); word != NULL && count < 39; word = strtok(NULL, " "))
        values[count++] = word;
    if (options_read(&forecast->options, count, values, &problem) != OPTIONS_RUN) {
        printf("%s\n", problem.text);
        abort();
    }
    forecast->glyphs = style_glyphs(forecast->options.style_given ? forecast->options.style : automatic);
    forecast->options.plumbing.palette = palette;
    if (!plumbing_start(&forecast->plumbing, &forecast->options.plumbing, forecast->options.seed))
        abort();
    forecast_window(forecast, columns, rows);
    for (uint64_t i = 0; i < forecast->options.warmup; ++i)
        plumbing_step(&forecast->plumbing);
}

void forecast_free(struct forecast *forecast)
{
    plumbing_free(&forecast->plumbing);
    picture_free(&forecast->before);
}

void forecast_step(struct forecast *forecast)
{
    copy_picture(&forecast->before, &forecast->plumbing.picture);
    plumbing_step(&forecast->plumbing);
    ++forecast->pictures;
}

static bool shown(const struct forecast *forecast, const struct screen *screen, bool explain)
{
    return screen_shows(screen, &forecast->plumbing.picture, screen->columns, forecast->glyphs,
                        forecast->options.player.bold, explain);
}

void forecast_check(struct screen *screen, void *data)
{
    struct forecast *forecast = data;

    if (forecast->failed)
        return;
    do
        forecast_step(forecast);
    while (same_picture(&forecast->before, &forecast->plumbing.picture));
    if (!shown(forecast, screen, true)) {
        forecast->failed = true;
        check_case("picture %d", (int)forecast->pictures);
        CHECK(!forecast->failed);
    }
}

bool forecast_find(struct forecast *forecast, const struct screen *screen, int most)
{
    for (int i = 0; i <= most; ++i) {
        if (shown(forecast, screen, false))
            return true;
        forecast_step(forecast);
    }
    /* once more, to say what is different from the last one */
    return shown(forecast, screen, true);
}

bool forecast_search(struct forecast *forecast, const struct screen *screen, int rounds, int most)
{
    size_t covered = 0;

    for (int row = 0; row < screen->rows; ++row)
        for (int column = 0; column < screen->columns; ++column)
            covered += strcmp(screen_at(screen, column, row)->text, " ") != 0;
    for (int round = 0; round < rounds; ++round) {
        forecast->plumbing.rounds = (uint64_t)round;
        plumbing_again(&forecast->plumbing);
        for (int i = 0; i < most; ++i) {
            forecast_step(forecast);
            if (forecast->plumbing.covered == covered && shown(forecast, screen, false))
                return true;
        }
    }
    return false;
}
