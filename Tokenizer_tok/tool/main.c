/* tok - show source code in colours, as HTML or as a list of tokens. */
#define _POSIX_C_SOURCE 200809L
#include "formats.h"
#include "save.h"

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { EXIT_GOOD = 0, EXIT_PROBLEMS = 1, EXIT_USAGE = 2, EXIT_FILE = 3 };

/* Larger than any source, but it stops input that never ends. */
#define DEFAULT_MAX_SIZE "256"

static const char usage_text[] =
    "Usage: tok [OPTION]... FILE\n"
    "\n"
    "Splits source code into tokens and writes it with colours. FILE may be - for\n"
    "standard input.\n"
    "\n"
    "Options:\n"
    "  --lang NAME          the language; the default follows from the name of FILE\n"
    "  --format FORMAT      ansi (default), html, json or tokens\n"
    "  --color WHEN         auto (default), always or never; for ansi. auto means on a\n"
    "                       terminal, unless NO_COLOR is set\n"
    "  --line-numbers       show line numbers; for ansi and html\n"
    "  --check              print only problems, as FILE:LINE:COLUMN: message\n"
    "  --output FILE        write to a file; an old one is replaced when all is written\n"
    "  --max-size MIB       refuse larger input; default " DEFAULT_MAX_SIZE ", 0: no limit\n"
    "  --list-languages     print names and file extensions of the languages\n"
    "  --help, --version    print this text or the version\n"
    "  --                   end of options\n"
    "\n"
    "Exit codes: 0 success; 1 --check found problems; 2 wrong usage or unknown\n"
    "language; 3 a file could not be read or written.\n";

typedef struct arguments {
    const char *file, *lang, *format, *color, *output, *max_size;
    size_t limit; /* max_size in bytes, 0: none */
    bool line_numbers, check;
} arguments;

/* ---- Messages ---- */

static void message(const char *format, ...)
{
    va_list list;

    fputs("tok: ", stderr);
    va_start(list, format);
    vfprintf(stderr, format, list);
    va_end(list);
    fputc('\n', stderr);
}

static int usage_error(const char *format, const char *detail)
{
    message(format, detail);
    fputs("Try \"tok --help\".\n", stderr);
    return EXIT_USAGE;
}

static int file_error(const char *file, int error)
{
    message("%s: %s", file, strerror(error));
    return EXIT_FILE;
}

/* ---- Command line ---- */

/* The value of "--name VALUE" or "--name=VALUE", or NULL if the argument is not
 * --name. Sets *missing if there is no value. */
static const char *option_value(const char *name, char **argv, int argc, int *i, bool *missing)
{
    size_t length = strlen(name);

    if (strncmp(argv[*i], name, length) != 0)
        return NULL;
    if (argv[*i][length] == '=')
        return argv[*i] + length + 1;
    if (argv[*i][length] != '\0')
        return NULL;
    if (*i + 1 == argc) {
        *missing = true;
        return NULL;
    }
    return argv[++*i];
}

static bool is_one_of(const char *text, const char *const *words, size_t count)
{
    size_t i;

    for (i = 0; i < count; i++) {
        if (strcmp(text, words[i]) == 0)
            return true;
    }
    return false;
}

/* A number of MiB; 0 means no limit. */
static bool read_limit(const char *text, size_t *limit)
{
    size_t number = 0;

    if (*text == '\0')
        return false;
    for (; *text != '\0'; text++) {
        if (*text < '0' || *text > '9' || number > (SIZE_MAX >> 20) / 10 - 1)
            return false;
        number = number * 10 + (size_t)(*text - '0');
    }
    *limit = number << 20;
    return true;
}

static void list_languages(void)
{
    size_t i, j;

    for (i = 0; i < tok_language_count(); i++) {
        const tok_language *l = tok_language_at(i);

        printf("%s:", l->name);
        for (j = 0; j < l->extensions.count; j++)
            printf(" .%s", l->extensions.items[j]);
        putchar('\n');
    }
}

/* Reads the command line. Returns -1 to go on, or an exit code. */
static int parse(int argc, char **argv, arguments *args)
{
    static const char *const formats[] = { "ansi", "html", "json", "tokens" };
    static const char *const colors[] = { "auto", "always", "never" };
    struct {
        const char *name;
        const char **value;
    } options[] = { { "--lang", &args->lang },
                    { "--format", &args->format },
                    { "--color", &args->color },
                    { "--output", &args->output },
                    { "--max-size", &args->max_size } };
    bool options_ended = false;
    int i;

    for (i = 1; i < argc; i++) {
        const char *arg = argv[i];
        bool missing = false, taken = false;
        size_t o;

        if (options_ended || arg[0] != '-' || arg[1] == '\0') {
            if (args->file != NULL)
                return usage_error("more than one file: \"%s\"", arg);
            args->file = arg;
            continue;
        }
        if (strcmp(arg, "--help") == 0) {
            fputs(usage_text, stdout);
            return EXIT_GOOD;
        }
        if (strcmp(arg, "--version") == 0) {
            printf("tok %s\n", tok_version());
            return EXIT_GOOD;
        }
        if (strcmp(arg, "--list-languages") == 0) {
            list_languages();
            return EXIT_GOOD;
        }
        for (o = 0; o < TOK_COUNT(options) && !taken && !missing; o++) {
            const char *value = option_value(options[o].name, argv, argc, &i, &missing);

            if (value != NULL) {
                *options[o].value = value;
                taken = true;
            }
        }
        if (missing)
            return usage_error("option %s needs a value", arg);
        if (taken)
            continue;
        if (strcmp(arg, "--") == 0)
            options_ended = true;
        else if (strcmp(arg, "--line-numbers") == 0)
            args->line_numbers = true;
        else if (strcmp(arg, "--check") == 0)
            args->check = true;
        else
            return usage_error("unknown option \"%s\"", arg);
    }

    if (args->file == NULL)
        return usage_error("%s", "no file given; use - for standard input");
    if (args->max_size == NULL)
        args->max_size = DEFAULT_MAX_SIZE;
    if (!read_limit(args->max_size, &args->limit))
        return usage_error("--max-size takes a number of MiB, not \"%s\"", args->max_size);
    if (args->format != NULL && args->check)
        return usage_error("%s", "--check has no --format");
    if (args->format == NULL)
        args->format = "ansi";
    if (!is_one_of(args->format, formats, TOK_COUNT(formats)))
        return usage_error("unknown format \"%s\"", args->format);
    if (args->color == NULL)
        args->color = "auto";
    if (!is_one_of(args->color, colors, TOK_COUNT(colors)))
        return usage_error("--color takes auto, always or never, not \"%s\"", args->color);
    if (args->line_numbers &&
        (args->check || (strcmp(args->format, "ansi") != 0 && strcmp(args->format, "html") != 0)))
        return usage_error("%s", "--line-numbers works with ansi and html only");
    return -1;
}

/* ---- Work ---- */

/* Reads up to the end of the input, but not more than one byte beyond the limit.
 * Returns NULL with errno set on failure: EFBIG if there is more. */
static char *read_all(FILE *in, size_t limit, size_t *length)
{
    size_t capacity = 65536, used = 0;
    char *text = malloc(capacity);

    while (text != NULL) {
        size_t got = fread(text + used, 1, capacity - used, in);

        used += got;
        if (limit != 0 && used > limit) {
            free(text);
            errno = EFBIG;
            return NULL;
        }
        if (used == capacity) {
            char *grown;

            capacity = capacity > SIZE_MAX / 2 ? SIZE_MAX : capacity * 2;
            if (limit != 0 && capacity > limit)
                capacity = limit + 1;
            grown = capacity == used ? NULL : realloc(text, capacity);
            if (grown == NULL)
                free(text);
            text = grown;
        } else if (ferror(in)) {
            int error = errno;

            free(text);
            errno = error;
            return NULL;
        } else {
            *length = used;
            return text;
        }
    }
    errno = ENOMEM;
    return NULL;
}

static int tokenize_file(const arguments *args, const tok_language *language, tok_list **list)
{
    bool is_stdin = strcmp(args->file, "-") == 0;
    FILE *in = is_stdin ? stdin : fopen(args->file, "rb");
    tok_rules *rules = NULL;
    tok_status status;
    size_t length = 0;
    char *text;
    int error;

    if (in == NULL)
        return file_error(args->file, errno);
    errno = 0;
    text = read_all(in, args->limit, &length);
    error = errno;
    if (!is_stdin)
        fclose(in);
    if (text == NULL && error == EFBIG && args->limit != 0) {
        message("%s: larger than %s MiB, see --max-size", args->file, args->max_size);
        return EXIT_FILE;
    }
    if (text == NULL)
        return file_error(args->file, error);

    status = tok_rules_new(language, NULL, &rules, NULL);
    if (status == TOK_OK)
        status = tok_tokenize(rules, text, length, NULL, list);
    tok_rules_free(&rules);
    free(text);
    if (status != TOK_OK) {
        message("%s: %s", args->file, tok_status_text(status));
        return EXIT_FILE;
    }
    return EXIT_GOOD;
}

static bool wants_colour(const arguments *args, FILE *out)
{
    const char *off = getenv("NO_COLOR");

    if (strcmp(args->color, "auto") != 0)
        return strcmp(args->color, "always") == 0;
    return (off == NULL || off[0] == '\0') && isatty(fileno(out));
}

static int write_result(const arguments *args, const tok_language *language, const tok_list *list,
                        FILE *out)
{
    output_options options = { language, args->file, false, args->line_numbers };
    tok_diagnostic problem;
    size_t i;

    if (args->check) {
        for (i = 0; tok_diagnostic_at(list, i, &problem) == TOK_OK; i++)
            fprintf(out, "%s:%zu:%zu: %s\n", args->file, problem.line, problem.column,
                    problem.message);
        return i == 0 ? EXIT_GOOD : EXIT_PROBLEMS;
    }
    if (strcmp(args->format, "html") == 0) {
        write_html(list, &options, out);
    } else if (strcmp(args->format, "json") == 0) {
        write_json(list, &options, out);
    } else if (strcmp(args->format, "tokens") == 0) {
        tok_dump(list, 0, tok_count(list), out);
    } else {
        options.colour = wants_colour(args, out);
        write_ansi(list, &options, out);
    }
    return EXIT_GOOD;
}

static int run(const arguments *args)
{
    const tok_language *language;
    const char *target = args->output == NULL ? "standard output" : args->output;
    saved_file saved = { .stream = stdout };
    tok_list *list = NULL;
    bool good;
    int code, error;

    if (args->lang != NULL) {
        language = tok_language_by_name(args->lang);
        if (language == NULL)
            return usage_error("unknown language \"%s\", see --list-languages", args->lang);
    } else if (strcmp(args->file, "-") == 0) {
        return usage_error("%s", "standard input needs --lang");
    } else {
        language = tok_language_by_file(args->file);
        if (language == NULL)
            return usage_error("no language known for \"%s\", use --lang", args->file);
    }

    code = tokenize_file(args, language, &list);
    if (code != EXIT_GOOD)
        return code;
    /* The input is in memory now, so it may be the same file. */
    if (args->output != NULL && !save_open(&saved, args->output)) {
        error = errno;
        tok_list_free(&list);
        return file_error(target, error);
    }
    errno = 0;
    code = write_result(args, language, list, saved.stream);
    error = errno;
    tok_list_free(&list);
    errno = error;
    good = ferror(saved.stream) == 0;
    if (args->output != NULL)
        good = save_close(&saved, good);
    else
        good = fflush(stdout) == 0 && good;
    if (!good)
        return file_error(target, errno != 0 ? errno : EIO);
    return code;
}

int main(int argc, char **argv)
{
    arguments args = { 0 };
    int code = parse(argc, argv, &args);

    if (code < 0)
        return run(&args);
    if (code == EXIT_GOOD && fflush(stdout) != 0)
        return file_error("standard output", errno);
    return code;
}
