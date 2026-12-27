/* Tests of the finished program with its output in a pipe or a file. */
#include "program_tests.h"

#include "check.h"
#include "session.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* FNV-1a, to compare long texts with a stored number. */
static uint64_t check_sum(const struct run *run)
{
    uint64_t sum = UINT64_C(0xCBF29CE484222325);
    for (size_t i = 0; i < run->size; ++i)
        sum = (sum ^ (unsigned char)run->output[i]) * UINT64_C(0x100000001B3);
    return sum;
}

/* `rows` lines with `columns` characters of `size` bytes or spaces. */
static void check_form(const struct run *run, int columns, int rows, int size)
{
    const char *at = run->output;

    CHECK_NUMBER(run->status, 0);
    CHECK_TEXT(run->errors, "");
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            unsigned char byte = (unsigned char)*at;
            if (!CHECK(byte == ' ' || (size == 1 ? byte > ' ' && byte < 0x7F : byte >= 0xC0)))
                return;
            at += byte == ' ' ? 1 : size;
        }
        if (!CHECK(*at == '\n'))
            return;
        ++at;
    }
    CHECK_NUMBER(at - run->output, run->size);
}

void test_print_sizes(void)
{
    static const int sizes[][2] = { { 1, 1 }, { 1, 50 }, { 50, 1 }, { 80, 24 }, { 1000, 1000 } };

    for (int i = 0; i < 5; ++i) {
        char arguments[80];
        check_case("%dx%d", sizes[i][0], sizes[i][1]);
        (void)snprintf(arguments, sizeof arguments, "--seed 3 --print %dx%d", sizes[i][0], sizes[i][1]);
        struct run run = run_program(arguments, NULL, NULL);
        check_form(&run, sizes[i][0], sizes[i][1], 3);
        run_free(&run);
        (void)snprintf(arguments, sizeof arguments, "--seed 3 --style ascii --print %dx%d", sizes[i][0],
                       sizes[i][1]);
        run = run_program(arguments, NULL, NULL);
        check_form(&run, sizes[i][0], sizes[i][1], 1);
        run_free(&run);
    }
}

static void check_same(const char *arguments_a, const char *environment_a, const char *arguments_b,
                       const char *environment_b, bool same)
{
    struct run a = run_program(arguments_a, NULL, environment_a);
    struct run b = run_program(arguments_b, NULL, environment_b);

    check_case("%s and %s", arguments_a, arguments_b);
    CHECK(a.status == 0 && b.status == 0 && a.size > 0);
    CHECK((strcmp(a.output, b.output) == 0) == same);
    run_free(&a);
    run_free(&b);
}

/* The pipes are the same in all styles, so the pictures can be translated. */
void test_print_styles(void)
{
    static const struct {
        const char *name, *glyphs[11];
    } styles[] = {
        { "heavy", { "━", "┃", "┏", "┓", "┗", "┛", "┣", "┫", "┳", "┻", "╋" } },
        { "light", { "─", "│", "┌", "┐", "└", "┘", "├", "┤", "┬", "┴", "┼" } },
        { "round", { "─", "│", "╭", "╮", "╰", "╯", "├", "┤", "┬", "┴", "┼" } },
        { "double", { "═", "║", "╔", "╗", "╚", "╝", "╠", "╣", "╦", "╩", "╬" } },
        { "ascii", { "-", "|", "+", "+", "+", "+", "+", "+", "+", "+", "+" } },
    };
    struct run heavy = run_program("--print 60x20 --seed 4 --pipes 3 --fill 100 --cross join --style heavy", NULL, "LC_ALL=C");
    int used[11] = { 0 };

    check_form(&heavy, 60, 20, 3);
    for (int i = 0; i < 5; ++i) {
        char arguments[120], *expected = malloc(heavy.size + 1);
        size_t size = 0;
        if (!CHECK(expected != NULL))
            break;
        for (const char *c = heavy.output; *c != '\0';) {
            int glyph = 0;
            while (glyph < 11 && strncmp(c, styles[0].glyphs[glyph], 3) != 0)
                ++glyph;
            if (glyph == 11) {
                expected[size++] = *c++;
            } else {
                size_t length = strlen(styles[i].glyphs[glyph]);
                memcpy(expected + size, styles[i].glyphs[glyph], length);
                size += length;
                c += 3;
                ++used[glyph];
            }
        }
        expected[size] = '\0';
        check_case("style %s", styles[i].name);
        (void)snprintf(arguments, sizeof arguments, "--print 60x20 --seed 4 --pipes 3 --fill 100 --cross join --style %s",
                       styles[i].name);
        struct run run = run_program(arguments, NULL, "LC_ALL=C");
        CHECK_NUMBER(run.status, 0);
        CHECK_TEXT(run.output, expected);
        run_free(&run);
        free(expected);
    }
    for (int i = 0; i < 11; ++i) {
        check_case("glyph %s", styles[0].glyphs[i]);
        CHECK(used[i] > 0);
    }
    run_free(&heavy);

    /* Only `auto` follows the locale. */
    check_same("--print 60x20 --seed 4", "LC_ALL=C.UTF-8", "--print 60x20 --seed 4 --style heavy", "LC_ALL=C", true);
    check_same("--print 60x20 --seed 4", "LC_ALL=C", "--print 60x20 --seed 4 --style ascii", "LC_ALL=C.UTF-8", true);
    check_same("--print 60x20 --seed 4 --style auto", "LC_CTYPE=C.UTF-8", "--print 60x20 --seed 4 --style heavy",
               NULL, true);
#ifdef __GLIBC__
    /* A locale that does not exist is like C. With musl every name means UTF-8. */
    check_same("--print 60x20 --seed 4", "LC_ALL=xx_YY.UTF-8", "--print 60x20 --seed 4 --style ascii", NULL, true);
#endif
}

void test_print_warmup(void)
{
    check_same("--print 80x24 --seed 5 --warmup 300 --frames 1", NULL, "--print 80x24 --seed 5 --frames 301", NULL, true);
    check_same("--print 80x24 --seed 5 --warmup 0 --frames 301", NULL, "--print 80x24 --seed 5 --frames 301", NULL, true);
    check_same("--print 80x24 --seed 5 --colors 24bit --warmup 299 --frames 1", NULL,
               "--print 80x24 --seed 5 --colors 24bit --frames 301", NULL, false);
    /* over the beginning of new rounds, with several pipes and random hues */
    check_same("--print 20x10 --seed 5 --pipes 4 --color random --colors 24bit --warmup 900 --frames 100", NULL,
               "--print 20x10 --seed 5 --pipes 4 --color random --colors 24bit --frames 1000", NULL, true);
    /* 500 pictures without --frames */
    check_same("--print 80x24 --seed 5 --warmup 200", NULL, "--print 80x24 --seed 5 --frames 700", NULL, true);
}

void test_print_seeds(void)
{
    static const struct {
        const char *arguments;
        uint64_t sum;
    } stored[] = {
        STORED_SUMS
    };

    for (size_t i = 0; i < sizeof stored / sizeof stored[0]; ++i) {
        struct run a = run_program(stored[i].arguments, NULL, NULL);
        struct run b = run_program(stored[i].arguments, NULL, "LC_ALL=C TERM=dumb NO_COLOR=1");
        check_case("%s, sum 0x%016llX", stored[i].arguments, (unsigned long long)check_sum(&a));
        CHECK_NUMBER(a.status, 0);
        CHECK(check_sum(&a) == stored[i].sum);
        CHECK(a.size == b.size && memcmp(a.output, b.output, a.size) == 0);
        run_free(&a);
        run_free(&b);
    }

    check_case("%s", "different seeds");
    struct run a = run_program("--print 80x24 --seed 1", NULL, NULL);
    struct run b = run_program("--print 80x24 --seed 2", NULL, NULL);
    struct run c = run_program("--print 80x24", NULL, NULL);
    struct run d = run_program("--print 80x24", NULL, NULL);
    CHECK(strcmp(a.output, b.output) != 0);
    CHECK(strcmp(c.output, d.output) != 0);
    run_free(&a);
    run_free(&b);
    run_free(&c);
    run_free(&d);

    /* Neither the time between pictures nor a time limit changes a picture. */
    check_case("%s", "other times");
    a = run_program("--print 80x24 --seed 1", NULL, NULL);
    b = run_program("--print 80x24 --seed 1 --delay 10000 --time 0.001 --frames 500", NULL, NULL);
    CHECK_TEXT(b.output, a.output);
    run_free(&a);
    run_free(&b);
}

void test_print_colours(void)
{
    struct run plain = run_program("--print 60x8 --seed 9", NULL, "LC_ALL=C.UTF-8 COLORTERM=truecolor TERM=xterm-256color");
    CHECK(strchr(plain.output, '\033') == NULL);

    static const struct {
        const char *mode, *start;
    } modes[] = { { "24bit", "\033[38;2;" }, { "256", "\033[38;5;" }, { "16", "\033[" } };
    for (int i = 0; i < 3; ++i) {
        char arguments[80];
        check_case("mode %s", modes[i].mode);
        (void)snprintf(arguments, sizeof arguments, "--print 60x8 --seed 9 --no-bold --colors %s", modes[i].mode);
        struct run run = run_program(arguments, NULL, "LC_ALL=C.UTF-8 NO_COLOR=1");
        CHECK(strstr(run.output, modes[i].start) != NULL);

        /* Without the sequences it is the plain picture; each line ends with a reset. */
        size_t used = 0;
        int resets = 0;
        for (const char *c = run.output; *c != '\0'; ++c) {
            if (*c == '\033') {
                if (strncmp(c, "\033[0m\n", 5) == 0)
                    ++resets;
                c += strcspn(c, "m");
                continue;
            }
            run.output[used++] = *c;
        }
        run.output[used] = '\0';
        CHECK_TEXT(run.output, plain.output);
        CHECK_NUMBER(resets, 8);
        run_free(&run);
    }
    struct run none = run_program("--print 60x8 --seed 9 --colors none", NULL, NULL);
    CHECK_TEXT(none.output, plain.output);
    run_free(&none);
    run_free(&plain);

    /* Bold and colours are independent of each other. */
    check_case("%s", "bold");
    struct run bold = run_program("--print 60x8 --seed 9 --colors 16 --bold", NULL, NULL);
    CHECK(strstr(bold.output, "\033[1") != NULL);
    run_free(&bold);
}

static void check_message(const char *arguments, const char *extra, const char *environment, int status,
                          const char *message)
{
    struct run run = run_program(arguments, extra, environment);

    check_case("%s %s", arguments, extra != NULL ? extra : "");
    CHECK_NUMBER(run.status, status);
    CHECK_NUMBER(run.size, 0);
    CHECK_TEXT(run.errors, message);
    run_free(&run);
}

void test_messages(void)
{
    static const char no_terminal[] =
        PROGRAM_NAME ": standard output is not a terminal; use --print 80x24 for text\n";
    static const char hint[] = "\n" PROGRAM_NAME ": '" PROGRAM_NAME " --help' shows all options\n";
    char message[400];

    check_message("", NULL, NULL, 1, no_terminal);
    check_message("--time 1", NULL, NULL, 1, no_terminal);
    /* A wrong command line is found first. */
    (void)snprintf(message, sizeof message, PROGRAM_NAME ": --delay: 0 is too small (1 to 10000)%s", hint);
    check_message("--delay 0", NULL, NULL, 2, message);
    (void)snprintf(message, sizeof message, PROGRAM_NAME ": unknown option --%s%s", "a[2Jb", hint);
    check_message("", "--a\033[2Jb\n", NULL, 2, message);
    (void)snprintf(message, sizeof message, PROGRAM_NAME ": surplus argument %s; only options are allowed%s",
                   "\xC3\xA9t\xC3\xA9", hint);
    check_message("--bold", "\xC3\xA9t\xC3\xA9", NULL, 2, message);
}

void test_help_and_version(void)
{
    struct run help = run_program("--help", NULL, NULL);
    CHECK_NUMBER(help.status, 0);
    CHECK_TEXT(help.errors, "");
    CHECK(strncmp(help.output, "Usage: " PROGRAM_NAME " [options]\n", 18 + sizeof PROGRAM_NAME - 1) == 0);
    run_free(&help);

    struct run version = run_program("--version", NULL, NULL);
    CHECK_NUMBER(version.status, 0);
    CHECK_TEXT(version.output, PROGRAM_NAME " " PROGRAM_VERSION "\n");
    run_free(&version);
}

/* Lets a shell connect the output with something that does not take it. */
static void check_lost_output(const char *command)
{
    char line[1200];

    check_case("%s", command);
    (void)snprintf(line, sizeof line, command, program_file);
    FILE *result = popen(line, "r");
    char text[300];
    size_t size = 0;
    if (!CHECK(result != NULL))
        return;
    size = fread(text, 1, sizeof text - 1, result);
    text[size] = '\0';
    (void)pclose(result);
    CHECK(strncmp(text, PROGRAM_NAME ": writing failed: ", sizeof PROGRAM_NAME + 17) == 0);
    CHECK(strstr(text, "\nstatus 1\n") != NULL);
}

void test_lost_output(void)
{
    check_lost_output("'%s' --print 80x24 2>&1 >&-; echo status $?");
    check_lost_output("'%s' --help 2>&1 >&-; echo status $?");
    /* The reader ends before the first byte arrives. */
    check_lost_output("exec 3>&1; { sleep 0.2; '%s' --print 1000x1000 2>&3; echo status $? >&3; } | true");
#ifdef __linux__
    check_lost_output("'%s' --print 80x24 2>&1 >/dev/full; echo status $?");
    check_lost_output("'%s' --version 2>&1 >/dev/full; echo status $?");
#endif
}
