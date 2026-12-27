/* The program from outside, without a terminal: options, --simulate, lists, status. */
#include "check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *program;
static char directory[256];
static char output[65536];
static char message[65536];

static const char *file_in(const char *name)
{
    static char paths[4][512];
    static int next;
    char *path = paths[next++ % 4];
    snprintf(path, sizeof paths[0], "%s/%s", directory, name);
    return path;
}

static void read_into(const char *path, char *text, size_t size)
{
    FILE *file = fopen(path, "r");
    text[0] = '\0';
    if (file != NULL) {
        text[fread(text, 1, size - 1, file)] = '\0';
        fclose(file);
    }
}

/* Runs the program with these arguments, written for the shell. Returns its status and fills `output` and `message`. */
static int run_into(const char *destination, const char *arguments)
{
    char command[4096];
    snprintf(command, sizeof command,
             "cd '%s' && HOME='%s' XDG_DATA_HOME='%s/data' LOGNAME=mira TERM=xterm '%s' %s </dev/null >'%s' 2>'%s'",
             directory, directory, directory, program, arguments, destination, file_in("message"));
    const int status = system(command);
    read_into(file_in("output"), output, sizeof output);
    read_into(file_in("message"), message, sizeof message);
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

static int run(const char *arguments)
{
    return run_into(file_in("output"), arguments);
}

static void test_simulate(void)
{
    check_case("--simulate");
    CHECK_NUMBER(run("--seed 254 --simulate 'jjj  jjjjjllll  lllll  '"), 0);
    CHECK_TEXT(output, " ....SS.... \n" /* half of the new piece is still above the board */
                       "|...SS.....|\n"
                       "|..........|\n|..........|\n|..........|\n|..........|\n|..........|\n|..........|\n"
                       "|..........|\n|..........|\n|..........|\n|..........|\n|..........|\n|..........|\n"
                       "|..........|\n|..........|\n|..........|\n|..........|\n"
                       "|....::....|\n"
                       "|...::.....|\n"
                       "|....J....L|\n"
                       "+----------+\n"
                       "points 214  rows 1  level 1  game running\n"
                       "hold -  next O Z T  seed 254\n");
    CHECK_TEXT(message, "");

    check_case("the clock, one event at a time");
    CHECK_NUMBER(run("--seed 254 --simulate '...'"), 0);
    CHECK_CONTAINS(output, "|..........|\n|..........|\n|..........|\n|...IIII...|\n");
    CHECK_NUMBER(run("--seed 254 --simulate \"$(printf '%020d' 0 | tr 0 .)\""), 0); /* 19 rows, then it settles */
    CHECK_CONTAINS(output, " ...J...... \n|...JJJ....|\n");
    CHECK_CONTAINS(output, "|...IIII...|\n+----------+\npoints 0 ");

    check_case("pause, end and other levels");
    CHECK_NUMBER(run("--seed 254 --simulate 'p....jj'"), 0);
    CHECK_CONTAINS(output, "|...IIII...|\n|..........|\n");
    CHECK_CONTAINS(output, "game paused");
    CHECK_NUMBER(run("--seed 254 --level 7 --simulate ' q  '"), 0);
    CHECK_CONTAINS(output, "points 38  rows 0  level 7  game ended");
    CHECK_NUMBER(run("--seed 254 --simulate \"$(printf '%080d' 0 | tr 0 ' ')\""), 0);
    CHECK_CONTAINS(output, "game over");
    CHECK_NUMBER(run("--seed 254 --keys abcdef --simulate 'aaad'"), 0);
    CHECK_CONTAINS(output, "|IIII......|\n+----------+\npoints 38 ");
    CHECK_NUMBER(run("--seed 254 --simulate \"$(printf 'c\\033[D\\033[D')\""), 0);
    CHECK_CONTAINS(output, "|.JJJ......|");
    CHECK_CONTAINS(output, "hold I");

    check_case("the same seed gives the same output, another seed another one");
    static char first[sizeof output];
    CHECK_NUMBER(run("--seed 77 --simulate 'jk  lx  c  ll  . .'"), 0);
    strcpy(first, output);
    CHECK_NUMBER(run("--seed 77 --simulate 'jk  lx  c  ll  . .'"), 0);
    CHECK_TEXT(output, first);
    CHECK_NUMBER(run("--seed 78 --simulate 'jk  lx  c  ll  . .'"), 0);
    CHECK(strcmp(output, first) != 0);
    CHECK_NUMBER(run("--simulate ''"), 0);
    strcpy(first, output);
    CHECK_NUMBER(run("--simulate ''"), 0);
    CHECK(strcmp(output, first) != 0); /* without --seed the seeds differ */

    check_case("unknown keys");
    CHECK_NUMBER(run("--simulate 'jj#'"), 2);
    CHECK_CONTAINS(message, "character 3");
    CHECK_TEXT(output, "");
}

static void test_words(void)
{
    check_case("help, version, wrong use");
    CHECK_NUMBER(run("--help"), 0);
    CHECK_TEXT(message, "");
    static const char *const options[] = {
        "--help", "--version", "--level", "--seed", "--keys", "--ascii", "--scores", "--no-scores", "--import-scores",
        "--name", "--show-scores", "--simulate"};
    for (size_t i = 0; i < sizeof options / sizeof options[0]; i++)
        CHECK_CONTAINS(output, options[i]);
    for (const char *line = output; line != NULL; line = strchr(line, '\n') != NULL ? strchr(line, '\n') + 1 : NULL)
        CHECK(strcspn(line, "\n") <= 80);
    CHECK_NUMBER(run("--version"), 0);
    CHECK_CONTAINS(output, "tetris ");
    CHECK_NUMBER(run("--level 21"), 2);
    CHECK_NUMBER(run("--wrong"), 2);
    CHECK_NUMBER(run("--keys jjjjjj"), 2);
    CHECK_TEXT(output, "");
    CHECK_CONTAINS(message, "twice");
    CHECK_NUMBER(run_into("/dev/full", "--help"), 1);

    check_case("no terminal");
    CHECK_NUMBER(run(""), 2);
    CHECK_CONTAINS(message, "needs a terminal");
}

static void test_lists(void)
{
    check_case("lists");
    CHECK_NUMBER(run("--show-scores"), 0);
    CHECK_TEXT(output, "The list of results is empty.\n");
    FILE *file = fopen(file_in("four"), "w");
    fputs("    212\t   106\t    2\tmira\n     95\t    95\t    1\tanonymous\nbroken\n", file);
    fclose(file);
    static const char shown[] =
        "Results from a list with four columns, which are counted in another way:\n"
        "  Rank      Result      Points  Level  Name\n"
        "     1         212         106      2  mira\n"
        "     2          95          95      1  anonymous\n";
    CHECK_NUMBER(run("--scores four --show-scores"), 0);
    CHECK_TEXT(output, shown);
    CHECK_CONTAINS(message, "line 3 of four is damaged and was skipped");
    CHECK_NUMBER(run("--import-scores four"), 0);
    CHECK_TEXT(output, shown);
    CHECK_NUMBER(run("--import-scores four"), 0);
    CHECK_TEXT(output, shown);
    CHECK_NUMBER(run("--show-scores"), 0);
    CHECK_TEXT(output, shown);
    CHECK_TEXT(message, "");
    CHECK_NUMBER(run("--import-scores missing"), 1);
    CHECK_CONTAINS(message, "cannot read missing");
    CHECK_NUMBER(run("--import-scores four --scores /dev/full"), 1);
    CHECK_NUMBER(run("--scores . --show-scores"), 1);
    CHECK_CONTAINS(message, "not a regular file");
    CHECK_NUMBER(run_into("/dev/full", "--scores four --show-scores"), 1);

    check_case("a limit for the size of files");
    char command[2048];
    snprintf(command, sizeof command,
             "cd '%s' && (ulimit -f 0; '%s' --scores limited --import-scores four) 2>&1 | cat >message", directory,
             program);
    CHECK_NUMBER(system(command), 0);
    read_into(file_in("message"), message, sizeof message);
    CHECK_CONTAINS(message, "cannot write limited: File too large");

    check_case("no home directory");
    CHECK_NUMBER(run("--no-scores --simulate ''"), 0);
}

int main(int count, char **arguments)
{
    if (count != 2) {
        fprintf(stderr, "usage: program_test PROGRAM\n");
        return 2;
    }
    static char absolute[4096];
    program = realpath(arguments[1], absolute);
    const char *base = getenv("TMPDIR");
    snprintf(directory, sizeof directory, "%s/tetris-test-XXXXXX", base != NULL && *base != '\0' ? base : "/tmp");
    if (program == NULL || mkdtemp(directory) == NULL) {
        perror(arguments[1]);
        return 2;
    }
    test_simulate();
    test_words();
    test_lists();
    char command[600];
    snprintf(command, sizeof command, "rm -rf '%s'", directory);
    CHECK_NUMBER(system(command), 0);
    return check_finish();
}
