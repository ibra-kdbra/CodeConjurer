#include "platform.h"

#include "editor.h"
#include "mem.h"
#include "replay.h"
#include "session.h"
#include "terminal.h"

#include <errno.h>
#include <langinfo.h>
#include <locale.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { STATUS_OK = 0, STATUS_ERROR = 1, STATUS_USAGE = 2 };

static const char help_text[] =
    "usage: mojan [OPTION]... [+LINE[:COLUMN]] [FILE]\n"
    "Edits a text file in the terminal. A FILE that does not exist is created when it is saved.\n"
    "\n"
    "  -R, --read-only      no change is possible\n"
    "      --tab-width N    distance of the tab stops, 1 to 16 (4)\n"
    "      --spaces         the Tab key inserts spaces\n"
    "      --syntax NAME    colours for this language, whatever the file is called; or none\n"
    "      --list-syntax    prints the names of the languages\n"
    "      --no-autoclose   brackets and quotes are not closed automatically\n"
    "      --osc52          copied text is also sent to the clipboard of the terminal\n"
    "      --colour MODE    auto, never, 16, 256 or full\n"
    "  -h, --help           prints this text\n"
    "      --version        prints the version\n"
    "\n"
    "Without a terminal:\n"
    "      --replay FILE    presses the keys that are written in FILE; - is standard input\n"
    "      --size ROWSxCOLUMNS   size of the window (24x80)\n"
    "      --dump WHAT      what is printed at the end: screen, text, colours or nothing\n"
    "\n"
    "Options in the variable MOJAN_OPTIONS come before those of the command line.\n"
    "In the editor, F1 shows all keys.\n";

struct arguments {
    struct options editor;
    const char *file, *replay;
    const char *colour;
    size_t line, column;
    int rows, cols;
    enum dump dump;
    bool sized, dumped;
    const char *origin; /* put in front of messages about options from the variable */
};

static int usage(const struct arguments *a, const char *format, ...)
{
    va_list args;

    fputs("mojan: ", stderr);
    if (a->origin)
        fprintf(stderr, "%s: ", a->origin);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputs(" (mojan --help shows the options)\n", stderr);
    return STATUS_USAGE;
}

static bool parse_int(const char *s, int min, int max, int *out)
{
    long value = 0;
    const char *p = s;

    for (; *p >= '0' && *p <= '9' && value <= max; p++)
        value = value * 10 + (*p - '0');
    if (p == s || *p || value < min || value > max)
        return false;
    *out = (int)value;
    return true;
}

static bool parse_size(const char *s, int *rows, int *cols)
{
    char part[16];
    const char *x = strchr(s, 'x');

    if (!x || (size_t)(x - s) >= sizeof part)
        return false;
    memcpy(part, s, (size_t)(x - s));
    part[x - s] = '\0';
    return parse_int(part, 1, SCREEN_ROWS_MAX, rows) && parse_int(x + 1, 1, SCREEN_COLS_MAX, cols);
}

static int list_syntax(void)
{
    size_t n, i;
    const struct language *l = language_list(&n);

    for (i = 0; i < n; i++)
        printf("%-12s %s\n", l[i].name, l[i].patterns);
    return STATUS_OK;
}

/* Is `arg` the option `name`? With a value it may be written --name=value or --name value. */
static bool is_option(const char *arg, const char *name, const char **value)
{
    size_t n = strlen(name);

    if (strncmp(arg, name, n) != 0 || (arg[n] && arg[n] != '='))
        return false;
    *value = arg[n] ? arg + n + 1 : NULL;
    return true;
}

/* Reads the arguments; returns -1 to go on, or the exit status. */
static int parse(struct arguments *a, int argc, char **argv)
{
    static const char *const with_value[] = {"--tab-width", "--syntax", "--colour", "--color",
                                             "--replay", "--size", "--dump"};
    bool options = true;
    int i;
    size_t k;

    for (i = 0; i < argc; i++) {
        const char *arg = argv[i], *value = NULL;

        if (options && strcmp(arg, "--") == 0 && !a->origin) {
            options = false;
            continue;
        }
        if (options && arg[0] == '+') {
            if (!editor_parse_place(arg + 1, strlen(arg + 1), &a->line, &a->column) || a->origin)
                return usage(a, "%s: write +12 or +12:5", arg);
            continue;
        }
        if (!options || arg[0] != '-') {
            if (a->origin)
                return usage(a, "%s: only options are allowed here", arg);
            if (a->file)
                return usage(a, "%s: only one file can be edited at a time", arg);
            if (!*arg)
                return usage(a, "the name of the file is empty");
            a->file = arg;
            continue;
        }
        if (strcmp(arg, "-") == 0)
            return usage(a, "-: standard input is the keyboard and cannot be edited");
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0)
            return fputs(help_text, stdout) < 0 ? STATUS_ERROR : STATUS_OK;
        if (strcmp(arg, "--version") == 0)
            return puts("mojan " MOJAN_VERSION) < 0 ? STATUS_ERROR : STATUS_OK;
        if (strcmp(arg, "--list-syntax") == 0)
            return list_syntax();
        if (strcmp(arg, "-R") == 0 || strcmp(arg, "--read-only") == 0) {
            a->editor.read_only = true;
            continue;
        }
        if (strcmp(arg, "--spaces") == 0) {
            a->editor.spaces = true;
            continue;
        }
        if (strcmp(arg, "--no-autoclose") == 0) {
            a->editor.autoclose = false;
            continue;
        }
        if (strcmp(arg, "--osc52") == 0) {
            a->editor.osc52 = true;
            continue;
        }
        for (k = 0; k < sizeof with_value / sizeof with_value[0]; k++)
            if (is_option(arg, with_value[k], &value))
                break;
        if (k == sizeof with_value / sizeof with_value[0])
            return usage(a, "%s: unknown option", arg);
        if (!value) {
            if (i + 1 == argc)
                return usage(a, "%s: a value is missing", arg);
            value = argv[++i];
        }
        switch (k) {
        case 0:
            if (!parse_int(value, 1, 16, &a->editor.tab_width))
                return usage(a, "%s: %s: write a number from 1 to 16", with_value[k], value);
            break;
        case 1:
            a->editor.syntax = language_by_name(value);
            a->editor.syntax_given = true;
            if (!a->editor.syntax && strcmp(value, "none") != 0)
                return usage(a, "--syntax: %s: unknown language, see --list-syntax", value);
            break;
        case 2:
        case 3:
            if (strcmp(value, "auto") && strcmp(value, "never") && strcmp(value, "16") &&
                strcmp(value, "256") && strcmp(value, "full"))
                return usage(a, "%s: %s: write auto, never, 16, 256 or full", with_value[k],
                             value);
            a->colour = value;
            break;
        case 4:
            a->replay = value;
            break;
        case 5:
            if (!parse_size(value, &a->rows, &a->cols))
                return usage(a, "--size: %s: write for example 24x80", value);
            a->sized = true;
            break;
        case 6:
            if (strcmp(value, "screen") == 0)
                a->dump = DUMP_SCREEN;
            else if (strcmp(value, "text") == 0)
                a->dump = DUMP_TEXT;
            else if (strcmp(value, "colours") == 0 || strcmp(value, "colors") == 0)
                a->dump = DUMP_COLOURS;
            else if (strcmp(value, "nothing") == 0)
                a->dump = DUMP_NOTHING;
            else
                return usage(a, "--dump: %s: write screen, text, colours or nothing", value);
            a->dumped = true;
            break;
        }
    }
    return -1;
}

/* Options in a variable, separated by blanks. The words stay in memory until the end. */
static int parse_variable(struct arguments *a, char *copy)
{
    static char *words[64];
    int count = 0, status;
    char *word;

    a->origin = "MOJAN_OPTIONS";
    for (word = strtok(copy, " \t\n"); word; word = strtok(NULL, " \t\n")) {
        if (count == 64)
            return usage(a, "too many options");
        words[count++] = word;
    }
    status = parse(a, count, words);
    a->origin = NULL;
    return status;
}

static enum colour_mode find_colours(const char *wanted)
{
    const char *term = getenv("TERM"), *more = getenv("COLORTERM"), *no = getenv("NO_COLOR");

    if (wanted && strcmp(wanted, "auto") != 0)
        return strcmp(wanted, "never") == 0 ? COLOUR_NEVER
             : strcmp(wanted, "16") == 0    ? COLOUR_16
             : strcmp(wanted, "256") == 0   ? COLOUR_256
                                            : COLOUR_FULL;
    if ((no && *no) || !term || !*term || strcmp(term, "dumb") == 0 || strstr(term, "-mono") ||
        strncmp(term, "vt", 2) == 0)
        return COLOUR_NEVER;
    if (more && (strcmp(more, "truecolor") == 0 || strcmp(more, "24bit") == 0))
        return COLOUR_FULL;
    if (strstr(term, "direct"))
        return COLOUR_FULL;
    if (strstr(term, "256color"))
        return COLOUR_256;
    return COLOUR_16;
}

static int replay(struct arguments *a, struct editor *e)
{
    struct replay_error error;
    char reason[REASON_SIZE], *keys = NULL;
    const char *name = a->replay;
    size_t n = 0, room = 0;
    bool missing;

    if (strcmp(name, "-") == 0) {
        name = "standard input";
        for (;;) {
            size_t got;
            if (!mem_reserve(&keys, &room, n + 65536, 1)) {
                fputs("mojan: standard input: not enough memory\n", stderr);
                mem_free(keys);
                return STATUS_ERROR;
            }
            got = fread(keys + n, 1, 65536, stdin);
            n += got;
            if (got == 0)
                break;
        }
        if (ferror(stdin)) {
            fprintf(stderr, "mojan: standard input: %s\n", strerror(errno));
            mem_free(keys);
            return STATUS_ERROR;
        }
    } else {
        struct file_look look;
        if (!file_read(name, &keys, &n, &look, &missing, reason)) {
            fprintf(stderr, "mojan: %s\n", reason);
            return STATUS_ERROR;
        }
    }
    editor_resize(e, a->rows, a->cols);
    if (!replay_run(e, keys, n, &error)) {
        fprintf(stderr, "mojan: %s:%zu:%zu: %s\n", name, error.line, error.column, error.what);
        mem_free(keys);
        return STATUS_USAGE;
    }
    mem_free(keys);
    if (!replay_dump(e, a->dump, stdout)) {
        fprintf(stderr, "mojan: standard output: %s\n", strerror(errno ? errno : ENOMEM));
        return STATUS_ERROR;
    }
    return STATUS_OK;
}

int main(int argc, char **argv)
{
    static struct editor editor;
    struct arguments a;
    const char *variable = getenv("MOJAN_OPTIONS");
    char *copy = NULL, reason[REASON_SIZE];
    int status = -1;

    memset(&a, 0, sizeof a);
    a.editor.tab_width = 4;
    a.editor.autoclose = true;
    a.rows = 24;
    a.cols = 80;
    if (variable && *variable) {
        copy = malloc(strlen(variable) + 1);
        if (!copy) {
            fputs("mojan: not enough memory\n", stderr);
            return STATUS_ERROR;
        }
        strcpy(copy, variable);
        status = parse_variable(&a, copy);
    }
    if (status < 0)
        status = parse(&a, argc > 0 ? argc - 1 : 0, argv + 1);
    if (status < 0 && !a.replay && (a.sized || a.dumped))
        status = usage(&a, "--size and --dump belong to --replay");
    if (status >= 0) {
        if (fflush(stdout) != 0) {
            fprintf(stderr, "mojan: standard output: %s\n", strerror(errno));
            status = STATUS_ERROR;
        }
        free(copy);
        return status;
    }

    file_rescue_prepare();
    if (!a.replay && !terminal_open(reason)) {
        fprintf(stderr, "mojan: a terminal is needed: %s\n", reason);
        free(copy);
        return STATUS_ERROR;
    }
    if (!editor_init(&editor, &a.editor)) {
        fputs("mojan: not enough memory\n", stderr);
        free(copy);
        return STATUS_ERROR;
    }
    if (a.file && !editor_open(&editor, a.file, reason)) {
        fprintf(stderr, "mojan: %s\n", reason);
        editor_free(&editor);
        free(copy);
        return STATUS_ERROR;
    }
    if (a.line)
        editor_go_to(&editor, a.line, a.column);
    if (a.replay) {
        status = replay(&a, &editor);
    } else {
        setlocale(LC_CTYPE, "");
        if (strcasecmp(nl_langinfo(CODESET), "UTF-8") != 0 &&
            strcasecmp(nl_langinfo(CODESET), "UTF8") != 0)
            editor_say(&editor, "Note: the locale is not UTF-8, but text is shown as UTF-8. "
                                "F1 shows all keys");
        editor_mention_rescued(&editor); /* is more important than the messages since then */
        status = session_run(&editor, find_colours(a.colour));
    }
    editor_free(&editor);
    free(copy);
    return status;
}
