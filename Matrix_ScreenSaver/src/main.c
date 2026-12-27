#include "characters.h"
#include "options.h"
#include "picture.h"
#include "player.h"
#include "program.h"
#include "rain.h"

#include <errno.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Pictures that --print calculates without --frames. */
#define PRINT_FRAMES 100

/* The rain as a scene for the player. */
struct view {
    struct rain rain;
    struct picture picture;
};

static enum scene_change view_resize(void *self, int columns, int rows)
{
    struct view *view = self;

    if (!rain_cover(&view->rain, columns, rows) || !picture_resize(&view->picture, columns, rows))
        return SCENE_NO_MEMORY;
    return SCENE_CONTINUES;
}

static bool view_step(void *self)
{
    struct view *view = self;
    return rain_step(&view->rain);
}

static const struct picture *view_picture(void *self)
{
    struct view *view = self;

    if (view->picture.cells != NULL)
        rain_draw(&view->rain, &view->picture);
    return &view->picture;
}

/* Everything written to standard output has arrived there, or a message says why
 * not. */
static bool output_arrived(void)
{
    if (fflush(stdout) == 0 && !ferror(stdout))
        return true;
    complain("writing failed: %s", strerror(errno));
    return false;
}

static int print_picture(struct view *view, const struct characters *characters,
                         const struct options *options)
{
    uint64_t pictures = options->player.frames != 0 ? options->player.frames : PRINT_FRAMES;
    bool attributes = options->palette_given && options->palette != PALETTE_NONE;
    struct text text = { 0 };
    bool good = view_resize(view, options->print_columns, options->print_rows) != SCENE_NO_MEMORY;

    for (uint64_t i = 0; good && i < pictures; ++i)
        good = view_step(view);
    if (good) {
        picture_text(view_picture(view), characters->glyphs, attributes, options->player.bold, &text);
        good = !text.failed;
    }
    if (good) {
        (void)fwrite(text.bytes, 1, text.size, stdout);
        good = output_arrived();
    } else {
        complain("not enough memory");
    }
    text_free(&text);
    return good ? STATUS_DONE : STATUS_FAILED;
}

static uint64_t seed_of_the_moment(void)
{
    struct timespec time = { 0, 0 };
    (void)clock_gettime(CLOCK_REALTIME, &time);
    uint64_t moment = (uint64_t)time.tv_sec * 1000000000 + (uint64_t)time.tv_nsec;
    struct random random = random_branch(moment, (uint64_t)getpid());
    return random_next(&random);
}

static int run(const struct options *options, const struct characters *characters)
{
    struct view view = { 0 };
    const struct scene scene = { &view, view_resize, view_step, view_picture, NULL, NULL };
    struct rain_rules rules = options->rain;
    int status;

    rules.glyphs = characters->count;
    rules.palette = options->palette_given ? options->palette
                    : options->print_rows != 0
                        ? PALETTE_NONE
                        : palette_guess(getenv("NO_COLOR"), getenv("TERM"), getenv("COLORTERM"));
    rain_start(&view.rain, &rules, options->seed_given ? options->seed : seed_of_the_moment());

    if (options->print_rows != 0)
        status = print_picture(&view, characters, options);
    else
        status = player_run(&scene, characters->glyphs, &options->player);
    rain_free(&view.rain);
    picture_free(&view.picture);
    return status;
}

int main(int count, char **arguments)
{
    struct options options;
    struct problem problem;
    struct characters characters;
    const char *wrong;

    /* Only the encoding of the characters is taken from the locale. */
    (void)setlocale(LC_CTYPE, "");
    /* A closed pipe is reported by the write that fails. */
    (void)signal(SIGPIPE, SIG_IGN);

    switch (options_read(&options, count, arguments, &problem)) {
    case OPTIONS_HELP:
        (void)fputs(options_help, stdout);
        return output_arrived() ? STATUS_DONE : STATUS_FAILED;
    case OPTIONS_VERSION:
        (void)puts(PROGRAM_NAME " " PROGRAM_VERSION);
        return output_arrived() ? STATUS_DONE : STATUS_FAILED;
    case OPTIONS_WRONG:
        complain("%s", problem.text);
        complain("'%s --help' shows all options", PROGRAM_NAME);
        return STATUS_USAGE;
    case OPTIONS_NO_MEMORY:
        complain("not enough memory");
        return STATUS_FAILED;
    case OPTIONS_RUN:
        break;
    }

    if (options.own_characters == NULL && options.set == SET_KATAKANA && !locale_is_utf8()) {
        complain("--chars katakana needs a locale with UTF-8 (see LC_ALL, LC_CTYPE and LANG)");
        return STATUS_FAILED;
    }
    if (options.print_rows == 0 && isatty(STDOUT_FILENO) != 1) {
        complain("standard output is not a terminal; use --print 80x24 for text");
        return STATUS_FAILED;
    }
    if (options.own_characters == NULL
            ? !characters_make(&characters, options.set)
            : characters_own(&characters, options.own_characters, &wrong) != OWN_GOOD) {
        complain("not enough memory");
        return STATUS_FAILED;
    }
    int status = run(&options, &characters);
    characters_free(&characters);
    return status;
}
