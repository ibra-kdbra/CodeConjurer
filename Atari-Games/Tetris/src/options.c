#include "options.h"

#include "rules.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void options_print_help(void)
{
    printf("tetris - a game for the text terminal\n"
           "\n"
           "Usage: tetris [options]\n"
           "\n"
           "  --level N             first level, 1 to %d (default 1)\n"
           "  --seed N              the same number gives the same pieces\n"
           "  --keys STRING         left, turn, right, drop, pause, end (default \"%s\")\n"
           "  --ascii               letters instead of colours\n"
           "\n"
           "  --name NAME           name in the list of results\n"
           "  --scores FILE         use this list of results\n"
           "  --no-scores           neither read nor write a list\n"
           "  --show-scores         print the list and end\n"
           "  --import-scores FILE  add the results of FILE to the list and print it\n"
           "\n"
           "  --simulate KEYS       play these keys without a terminal and print the board;\n"
           "                        a \".\" lets time pass until something happens by itself\n"
           "  --help, --version\n"
           "\n"
           "In the game:\n"
           "  j l, a d, left right  move             c      hold\n"
           "  k z                   turn left        p      pause\n"
           "  x, up                 turn right       ? h    help\n"
           "  s, down               one row down     q      end\n"
           "  space                 drop; a second time settles the piece\n"
           "\n"
           "Exit status: 0 normal end, 1 a result could not be stored or read,\n"
           "2 wrong use or no terminal.\n",
           FIRST_LEVEL_MAX, default_keys);
}

__attribute__((format(printf, 1, 2)))
static bool wrong(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    fputs("tetris: ", stderr);
    vfprintf(stderr, format, arguments);
    fputs("\nTry: tetris --help\n", stderr);
    va_end(arguments);
    return false;
}

static bool whole_number(const char *text, unsigned long long limit, unsigned long long *number)
{
    if (*text < '0' || *text > '9')
        return false;
    char *end;
    errno = 0;
    *number = strtoull(text, &end, 10);
    return errno == 0 && *end == '\0' && *number <= limit;
}

/* Colours are left out if the user or the terminal asks for it. */
static bool wants_letters(void)
{
    const char *no_colour = getenv("NO_COLOR");
    const char *terminal = getenv("TERM");
    return (no_colour != NULL && *no_colour != '\0') || terminal == NULL || *terminal == '\0'
           || strcmp(terminal, "dumb") == 0;
}

static const char *login_name(void)
{
    const char *const variables[] = {"LOGNAME", "USER"};
    for (int i = 0; i < 2; i++) {
        const char *name = getenv(variables[i]);
        if (name != NULL && *name != '\0')
            return name;
    }
    return "";
}

static bool set_value(Options *options, const char *option, const char *value)
{
    unsigned long long number;
    if (strcmp(option, "--level") == 0) {
        if (!whole_number(value, FIRST_LEVEL_MAX, &number) || number == 0)
            return wrong("--level needs a number from 1 to %d, not \"%s\"", FIRST_LEVEL_MAX, value);
        options->level = (int)number;
    } else if (strcmp(option, "--seed") == 0) {
        if (!whole_number(value, UINT64_MAX, &number))
            return wrong("--seed needs a number from 0 to %llu, not \"%s\"", (unsigned long long)UINT64_MAX, value);
        options->seed = number;
        options->seed_given = true;
    } else if (strcmp(option, "--keys") == 0) {
        const char *problem = keymap_set(&options->keys, value);
        if (problem != NULL)
            return wrong("--keys \"%s\" %s", value, problem);
    } else if (strcmp(option, "--name") == 0) {
        clean_name(value, options->name);
    } else if (*value == '\0' && strcmp(option, "--simulate") != 0) {
        return wrong("%s needs the name of a file", option);
    } else if (strcmp(option, "--scores") == 0) {
        options->scores = value;
    } else if (strcmp(option, "--import-scores") == 0) {
        options->import = value;
    } else {
        options->simulate = value;
    }
    return true;
}

bool options_read(Options *options, int count, char *const *arguments)
{
    static const char *const with_value[] = {
        "--level", "--seed", "--keys", "--name", "--scores", "--import-scores", "--simulate"};
    memset(options, 0, sizeof *options);
    options->level = 1;
    options->letters = wants_letters();
    keymap_set(&options->keys, default_keys);
    clean_name(login_name(), options->name);

    const struct {
        const char *name;
        bool *target;
    } switches[] = {
        {"--help", &options->help},           {"--version", &options->version},
        {"--ascii", &options->letters},       {"--no-scores", &options->no_scores},
        {"--show-scores", &options->show_scores},
    };

    for (int i = 1; i < count; i++) {
        const char *argument = arguments[i];
        bool known = false;
        for (size_t s = 0; s < sizeof switches / sizeof switches[0]; s++) {
            if (strcmp(argument, switches[s].name) == 0) {
                *switches[s].target = true;
                known = true;
            }
        }
        for (size_t v = 0; v < sizeof with_value / sizeof with_value[0] && !known; v++) {
            const size_t length = strlen(with_value[v]);
            if (strncmp(argument, with_value[v], length) != 0)
                continue;
            const char *value;
            if (argument[length] == '=')
                value = argument + length + 1;
            else if (argument[length] != '\0')
                continue;
            else if (i + 1 < count)
                value = arguments[++i];
            else
                return wrong("%s needs a value", with_value[v]);
            if (!set_value(options, with_value[v], value))
                return false;
            known = true;
        }
        if (!known)
            return wrong("unknown argument \"%s\"", argument);
    }

    if (options->no_scores && (options->scores != NULL || options->show_scores || options->import != NULL))
        return wrong("--no-scores does not go together with --scores, --show-scores or --import-scores");
    if (options->simulate != NULL && strchr(options->keys.classic, '.') != NULL)
        return wrong("--simulate needs the \".\" for the clock, so it cannot be one of the --keys");
    return true;
}
