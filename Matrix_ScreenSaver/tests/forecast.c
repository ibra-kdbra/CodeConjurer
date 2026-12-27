#include "forecast.h"

#include "check.h"
#include "compare.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void draw(struct forecast *forecast)
{
    copy_picture(&forecast->before, &forecast->picture);
    rain_draw(&forecast->rain, &forecast->picture);
}

void forecast_window(struct forecast *forecast, int columns, int rows)
{
    if (!rain_cover(&forecast->rain, columns, rows) || !picture_resize(&forecast->picture, columns, rows))
        abort();
    rain_draw(&forecast->rain, &forecast->picture);
}

void forecast_start(struct forecast *forecast, const char *arguments, enum palette palette,
                    int columns, int rows)
{
    char text[300], name[] = "matrix";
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
    if (!characters_make(&forecast->characters, forecast->options.set))
        abort();
    forecast->options.rain.glyphs = forecast->characters.count;
    forecast->options.rain.palette = palette;
    rain_start(&forecast->rain, &forecast->options.rain, forecast->options.seed);
    forecast_window(forecast, columns, rows);
}

void forecast_free(struct forecast *forecast)
{
    characters_free(&forecast->characters);
    rain_free(&forecast->rain);
    picture_free(&forecast->picture);
    picture_free(&forecast->before);
}

void forecast_step(struct forecast *forecast)
{
    if (!rain_step(&forecast->rain))
        abort();
    draw(forecast);
}

void forecast_check(struct screen *screen, void *data)
{
    struct forecast *forecast = data;

    if (forecast->failed)
        return;
    do
        forecast_step(forecast);
    while (same_picture(&forecast->before, &forecast->picture));
    if (!screen_shows(screen, &forecast->picture, screen->columns, forecast->characters.glyphs,
                      forecast->options.player.bold, true)) {
        forecast->failed = true;
        check_case("picture %d", (int)forecast->rain.pictures);
        CHECK(!forecast->failed);
    }
}

bool forecast_find(struct forecast *forecast, const struct screen *screen, int columns, int most)
{
    for (int i = 0; i <= most; ++i) {
        if (screen_shows(screen, &forecast->picture, columns, forecast->characters.glyphs,
                         forecast->options.player.bold, false))
            return true;
        forecast_step(forecast);
    }
    /* once more, to say what is different from the last one */
    return screen_shows(screen, &forecast->picture, columns, forecast->characters.glyphs,
                        forecast->options.player.bold, true);
}
