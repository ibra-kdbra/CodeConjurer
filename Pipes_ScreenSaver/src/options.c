#include "options.h"

#include "number.h"

#include <string.h>

#define MOST_PIPES 1000
#define LONGEST_WARMUP 1000000
#define LARGEST_PRINT 1000
#define LONGEST_TIME 1000000000 /* seconds */

enum option {
    DELAY, PIPES, BENDS, FILL, WARMUP, CROSS, STYLE, COLOR, VARIANCE, BOLD, NO_BOLD, COLORS,
    TIME, FRAMES, SEED, ANY_KEY, PRINT, HELP, VERSION, OPTION_COUNT
};

static const struct option_form forms[OPTION_COUNT] = {
    [DELAY] = { 'd', "delay", "1 to 10000" },
    [PIPES] = { 'p', "pipes", "1 to 1000" },
    [BENDS] = { 'T', "turn", "0 to 100" },
    [FILL] = { 'f', "fill", "1 to 100" },
    [WARMUP] = { 'w', "warmup", "0 to 1000000" },
    [CROSS] = { 'x', "cross", "over or join" },
    [STYLE] = { 'S', "style", "auto, heavy, light, round, double or ascii" },
    [COLOR] = { 'c', "color", "random, black, red, green, yellow, blue, magenta, cyan, white or "
                              "six hexadecimal digits" },
    [VARIANCE] = { 'v', "variance", "0 to 255" },
    [BOLD] = { 'b', "bold", NULL },
    [NO_BOLD] = { 'B', "no-bold", NULL },
    [COLORS] = { 0, "colors", "auto, 24bit, 256, 16 or none" },
    [TIME] = { 't', "time", "above 0, up to 1000000000" },
    [FRAMES] = { 'n', "frames", "1 to 18446744073709551615" },
    [SEED] = { 's', "seed", "0 to 18446744073709551615" },
    [ANY_KEY] = { 0, "any-key", NULL },
    [PRINT] = { 0, "print", "COLUMNSxROWS, 1x1 to 1000x1000" },
    [HELP] = { 'h', "help", NULL },
    [VERSION] = { 0, "version", NULL },
};

const char options_help[] =
    "Usage: pipes [options]\n"
    "\n"
    "Pipes grow over the terminal. q, Escape or Ctrl-C ends the program.\n"
    "\n"
    "Pipes:\n"
    "  -p, --pipes N         pipes that grow at the same time (1 to 1000) [1]\n"
    "  -T, --turn P          chance of a bend in percent, for each piece\n"
    "                        (0 to 100) [20]\n"
    "  -x, --cross MODE      where pipes meet: over = the new one hides the old one,\n"
    "                        join = they are connected [over]\n"
    "  -f, --fill P          begin again when this part of the window is covered, in\n"
    "                        percent (1 to 100); 100 never begins again [70]\n"
    "  -w, --warmup N        calculate N pictures before the first one is shown\n"
    "                        (0 to 1000000) [0]\n"
    "  -S, --style NAME      heavy, light, round, double, ascii or auto, which is\n"
    "                        heavy with UTF-8 and ascii without it [auto]\n"
    "\n"
    "Colours:\n"
    "  -c, --color COLOUR    black, red, green, yellow, blue, magenta, cyan, white,\n"
    "                        six hexadecimal digits RRGGBB, or random for strong\n"
    "                        colours of any hue [991999 = magenta]\n"
    "  -v, --variance N      largest difference of each channel from that colour\n"
    "                        (0 to 255) [25]\n"
    "  -b, --bold            bold characters\n"
    "  -B, --no-bold         normal characters [this is the default]\n"
    "      --colors MODE     what the terminal can show: auto, 24bit, 256, 16 or\n"
    "                        none [auto]\n"
    "\n"
    "Time:\n"
    "  -d, --delay MS        milliseconds between two pictures (1 to 10000) [15]\n"
    "  -t, --time SECONDS    end after this time, as in 2.5 (above 0) [no limit]\n"
    "  -n, --frames N        end after N pictures (1 or more) [no limit]\n"
    "      --any-key         every key ends the program [off]\n"
    "\n"
    "Pictures that can be repeated:\n"
    "  -s, --seed N          start of the random numbers, 0 to 18446744073709551615\n"
    "                        [different each time]\n"
    "      --print COLUMNSxROWS\n"
    "                        write the last picture as text to standard output,\n"
    "                        without a terminal (1x1 to 1000x1000); this is picture\n"
    "                        500 if --frames does not say otherwise [off]\n"
    "\n"
    "  -h, --help            show this text\n"
    "      --version         show the version\n"
    "\n"
    "Keys: space or p pauses, + is faster and - slower, c begins with an empty\n"
    "window, Ctrl-Z stops the program until fg, and q, Escape or Ctrl-C ends it.\n";

static bool read_palette(const char *value, struct options *options, struct problem *problem)
{
    static const char *const names[] = { "none", "16", "256", "24bit" };

    options->palette_given = strcmp(value, "auto") != 0;
    if (!options->palette_given)
        return true;
    for (int i = 0; i < 4; ++i) {
        if (strcmp(value, names[i]) == 0) {
            options->palette = (enum palette)i;
            return true;
        }
    }
    problem_with(problem, &forms[COLORS], value, "is unknown");
    return false;
}

static bool read_style(const char *value, struct options *options, struct problem *problem)
{
    options->style_given = strcmp(value, "auto") != 0;
    if (!options->style_given || style_name(value, &options->style))
        return true;
    problem_with(problem, &forms[STYLE], value, "is unknown");
    return false;
}

static bool read_cross(const char *value, struct options *options, struct problem *problem)
{
    options->plumbing.join = strcmp(value, "join") == 0;
    if (options->plumbing.join || strcmp(value, "over") == 0)
        return true;
    problem_with(problem, &forms[CROSS], value, "is unknown");
    return false;
}

static bool read_colour(const char *value, struct options *options, struct problem *problem)
{
    options->plumbing.any_hue = strcmp(value, "random") == 0;
    if (options->plumbing.any_hue || colour_read(value, &options->plumbing.colour))
        return true;
    problem_with(problem, &forms[COLOR], value, "is not a colour");
    return false;
}

static enum options_result read_option(enum option option, const char *value,
                                       struct options *options, struct problem *problem)
{
    const struct option_form *form = &forms[option];
    uint64_t number = 0;
    bool good = true;

    switch (option) {
    case DELAY:
        good = value_whole(form, value, DELAY_LEAST, DELAY_MOST, &options->player.delay, problem);
        break;
    case PIPES:
        good = value_whole(form, value, 1, MOST_PIPES, &number, problem);
        options->plumbing.pipes = (int)number;
        break;
    case BENDS:
        good = value_decimal(form, value, 0, 100 * NUMBER_ONE, &options->plumbing.turn, problem);
        break;
    case FILL:
        good = value_whole(form, value, 1, 100, &number, problem);
        options->plumbing.fill = (int)number;
        break;
    case WARMUP:
        good = value_whole(form, value, 0, LONGEST_WARMUP, &options->warmup, problem);
        break;
    case CROSS:
        good = read_cross(value, options, problem);
        break;
    case STYLE:
        good = read_style(value, options, problem);
        break;
    case COLOR:
        good = read_colour(value, options, problem);
        break;
    case VARIANCE:
        good = value_whole(form, value, 0, 255, &number, problem);
        options->plumbing.variance = (int)number;
        break;
    case BOLD:
        options->player.bold = true;
        break;
    case NO_BOLD:
        options->player.bold = false;
        break;
    case COLORS:
        good = read_palette(value, options, problem);
        break;
    case TIME:
        good = value_decimal(form, value, 0, LONGEST_TIME * NUMBER_ONE, &options->player.time,
                             problem);
        if (good && options->player.time == 0) {
            good = false;
            problem_with(problem, form, value, "is too small");
        }
        break;
    case FRAMES:
        good = value_whole(form, value, 1, UINT64_MAX, &options->player.frames, problem);
        break;
    case SEED:
        good = value_whole(form, value, 0, UINT64_MAX, &options->seed, problem);
        options->seed_given = true;
        break;
    case ANY_KEY:
        options->player.any_key = true;
        break;
    case PRINT:
        good = value_size(form, value, LARGEST_PRINT, &options->print_columns, &options->print_rows,
                          problem);
        break;
    case HELP:
        return OPTIONS_HELP;
    case VERSION:
        return OPTIONS_VERSION;
    case OPTION_COUNT:
        break;
    }
    return good ? OPTIONS_RUN : OPTIONS_WRONG;
}

enum options_result options_read(struct options *options, int count, char **arguments,
                                 struct problem *problem)
{
    struct arguments walk;
    const char *value;

    *options = (struct options){
        .player = { .delay = 15 },
        .plumbing = { .pipes = 1, .turn = 20 * NUMBER_ONE, .fill = 70,
                      .colour = { 0x99, 0x19, 0x99 }, .variance = 25 },
    };
    arguments_start(&walk, count, arguments, forms, OPTION_COUNT);
    for (;;) {
        int option = arguments_next(&walk, &value, problem);
        if (option == ARGUMENTS_END)
            return OPTIONS_RUN;
        if (option == ARGUMENTS_WRONG)
            return OPTIONS_WRONG;
        enum options_result result = read_option((enum option)option, value, options, problem);
        if (result != OPTIONS_RUN)
            return result;
    }
}
