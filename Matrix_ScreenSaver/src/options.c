#include "options.h"

#include "number.h"

#include <string.h>

#define LONGEST_LINE 1000
#define LARGEST_GAP 1000
#define LARGEST_PRINT 1000
#define LONGEST_TIME 1000000000 /* seconds */

enum option {
    DELAY, LENGTH, GAP, RATE, COLOR, VARIANCE, BOLD, NO_BOLD, CHARS, COLORS,
    TIME, FRAMES, SEED, ANY_KEY, PRINT, HELP, VERSION, OPTION_COUNT
};

static const struct option_form forms[OPTION_COUNT] = {
    [DELAY] = { 'd', "delay", "1 to 10000" },
    [LENGTH] = { 'l', "length", "MIN-MAX or one number, smallest first, 1 to 1000" },
    [GAP] = { 'g', "gap", "0 to 1000" },
    [RATE] = { 'r', "rate", "0.1 to 100" },
    [COLOR] = { 'c', "color", "black, red, green, yellow, blue, magenta, cyan, white or six "
                              "hexadecimal digits" },
    [VARIANCE] = { 'v', "variance", "0 to 255" },
    [BOLD] = { 'b', "bold", NULL },
    [NO_BOLD] = { 'B', "no-bold", NULL },
    [CHARS] = { 'C', "chars", "ascii, digits, binary, katakana, or = followed by visible "
                              "characters that are one column wide" },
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
    "Usage: matrix [options]\n"
    "\n"
    "Random characters fall down the terminal. q, Escape or Ctrl-C ends the program.\n"
    "\n"
    "Rain:\n"
    "  -l, --length MIN-MAX  length of the lines, both limits included; a single\n"
    "                        number gives all lines this length (1 to 1000) [5-25]\n"
    "  -g, --gap N           least number of free rows between two lines of one\n"
    "                        column (0 to 1000) [10]\n"
    "  -r, --rate P          chance in percent, per picture, that a free column\n"
    "                        starts a line (0.1 to 100) [7]\n"
    "  -C, --chars SET       ascii, digits, binary, katakana, or = followed by your\n"
    "                        own characters, as in --chars '=<>+-*' [ascii]\n"
    "\n"
    "Colours:\n"
    "  -c, --color COLOUR    black, red, green, yellow, blue, magenta, cyan, white\n"
    "                        or six hexadecimal digits RRGGBB [green = 199919]\n"
    "  -v, --variance N      largest difference of each channel from that colour\n"
    "                        (0 to 255) [25]\n"
    "  -b, --bold            bold characters [this is the default]\n"
    "  -B, --no-bold         normal characters\n"
    "      --colors MODE     what the terminal can show: auto, 24bit, 256, 16 or\n"
    "                        none [auto]\n"
    "\n"
    "Time:\n"
    "  -d, --delay MS        milliseconds between two pictures (1 to 10000) [50]\n"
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
    "                        100 if --frames does not say otherwise [off]\n"
    "\n"
    "  -h, --help            show this text\n"
    "      --version         show the version\n"
    "\n"
    "Keys: space or p pauses, + is faster and - slower, Ctrl-Z stops the program\n"
    "until fg, and q, Escape or Ctrl-C ends it.\n";

static bool read_length(const char *value, struct rain_rules *rain, struct problem *problem)
{
    const char *dash = strchr(value, '-');
    size_t size = dash == NULL ? strlen(value) : (size_t)(dash - value);
    uint64_t least, most;
    char first[8];

    if (size < sizeof first) {
        memcpy(first, value, size);
        first[size] = '\0';
        if (number_whole(first, 1, LONGEST_LINE, &least) == NUMBER_GOOD
            && number_whole(dash == NULL ? first : dash + 1, least, LONGEST_LINE, &most) == NUMBER_GOOD) {
            rain->shortest = (int)least;
            rain->longest = (int)most;
            return true;
        }
    }
    problem_with(problem, &forms[LENGTH], value, "is not a range");
    return false;
}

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

static enum options_result read_characters(const char *value, struct options *options,
                                           struct problem *problem)
{
    struct characters own;
    const char *wrong;

    if (value[0] != '=') {
        options->own_characters = NULL;
        if (characters_name(value, &options->set))
            return OPTIONS_RUN;
        problem_with(problem, &forms[CHARS], value, "is unknown");
        return OPTIONS_WRONG;
    }
    options->own_characters = value + 1;
    switch (characters_own(&own, value + 1, &wrong)) {
    case OWN_WRONG:
        problem_with(problem, &forms[CHARS], value, wrong);
        return OPTIONS_WRONG;
    case OWN_NO_MEMORY:
        return OPTIONS_NO_MEMORY;
    case OWN_GOOD:
        break;
    }
    characters_free(&own);
    return OPTIONS_RUN;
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
    case LENGTH:
        good = read_length(value, &options->rain, problem);
        break;
    case GAP:
        good = value_whole(form, value, 0, LARGEST_GAP, &number, problem);
        options->rain.gap = (int)number;
        break;
    case RATE:
        good = value_decimal(form, value, NUMBER_ONE / 10, 100 * NUMBER_ONE, &options->rain.rate,
                             problem);
        break;
    case COLOR:
        good = colour_read(value, &options->rain.colour);
        if (!good)
            problem_with(problem, form, value, "is not a colour");
        break;
    case VARIANCE:
        good = value_whole(form, value, 0, 255, &number, problem);
        options->rain.variance = (int)number;
        break;
    case BOLD:
        options->player.bold = true;
        break;
    case NO_BOLD:
        options->player.bold = false;
        break;
    case CHARS:
        return read_characters(value, options, problem);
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
        .player = { .delay = 50, .bold = true },
        .rain = { .shortest = 5, .longest = 25, .gap = 10, .rate = 7 * NUMBER_ONE,
                  .colour = { 0x19, 0x99, 0x19 }, .variance = 25 },
        .set = SET_ASCII,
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
