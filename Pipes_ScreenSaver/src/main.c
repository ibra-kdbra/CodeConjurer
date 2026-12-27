#include "options.h"
#include "picture.h"
#include "player.h"
#include "plumbing.h"
#include "program.h"
#include "style.h"

#include <errno.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* Pictures that --print calculates without --frames. */
#define PRINT_FRAMES 500

/* A window full of pipes stays for one second. */
#define FULL_TIME 1000

/* The pipes as a scene for the player. */
struct view {
    struct plumbing plumbing;
    uint64_t warmup; /* pictures that are still to be left out */
};

static enum scene_change view_resize(void *self, int columns, int rows)
{
    struct view *view = self;

    if (!plumbing_resize(&view->plumbing, columns, rows))
        return SCENE_NO_MEMORY;
    for (; view->warmup > 0; --view->warmup)
        plumbing_step(&view->plumbing);
    return SCENE_RESTARTS;
}

static bool view_step(void *self)
{
    struct view *view = self;
    plumbing_step(&view->plumbing);
    return true;
}

static const struct picture *view_picture(void *self)
{
    struct view *view = self;
    return &view->plumbing.picture;
}

static bool view_key(void *self, int key)
{
    struct view *view = self;

    if (key != 'c')
        return false;
    plumbing_again(&view->plumbing);
    return true;
}

static unsigned view_stay(void *self)
{
    struct view *view = self;
    return plumbing_full(&view->plumbing) ? FULL_TIME : 0;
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

static int print_picture(struct view *view, const struct glyph *glyphs, const struct options *options)
{
    uint64_t pictures = options->player.frames != 0 ? options->player.frames : PRINT_FRAMES;
    bool attributes = options->palette_given && options->palette != PALETTE_NONE;
    struct text text = { 0 };
    bool good = view_resize(view, options->print_columns, options->print_rows) != SCENE_NO_MEMORY;

    if (good) {
        for (uint64_t i = 0; i < pictures; ++i)
            plumbing_step(&view->plumbing);
        picture_text(view_picture(view), glyphs, attributes, options->player.bold, &text);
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

static int run(const struct options *options)
{
    struct view view = { .warmup = options->warmup };
    const struct scene scene = { &view, view_resize, view_step, view_picture, view_key, view_stay };
    struct plumbing_rules rules = options->plumbing;
    enum style style = options->style_given ? options->style
                       : locale_is_utf8()   ? STYLE_HEAVY
                                            : STYLE_ASCII;
    int status;

    rules.palette = options->palette_given ? options->palette
                    : options->print_rows != 0
                        ? PALETTE_NONE
                        : palette_guess(getenv("NO_COLOR"), getenv("TERM"), getenv("COLORTERM"));
    if (!plumbing_start(&view.plumbing, &rules, options->seed_given ? options->seed : seed_of_the_moment())) {
        complain("not enough memory");
        return STATUS_FAILED;
    }

    if (options->print_rows != 0)
        status = print_picture(&view, style_glyphs(style), options);
    else
        status = player_run(&scene, style_glyphs(style), &options->player);
    plumbing_free(&view.plumbing);
    return status;
}

int main(int count, char **arguments)
{
    struct options options;
    struct problem problem;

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
    case OPTIONS_RUN:
        break;
    }

    /* Text can go into a file and be shown somewhere else; a terminal has to
     * know the characters now. */
    if (options.print_rows == 0 && options.style_given && options.style != STYLE_ASCII
        && !locale_is_utf8()) {
        complain("this --style needs a locale with UTF-8 (see LC_ALL, LC_CTYPE and LANG); "
                 "--style ascii does not");
        return STATUS_FAILED;
    }
    if (options.print_rows == 0 && isatty(STDOUT_FILENO) != 1) {
        complain("standard output is not a terminal; use --print 80x24 for text");
        return STATUS_FAILED;
    }
    return run(&options);
}
