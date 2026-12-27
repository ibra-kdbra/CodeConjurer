#include "check.h"
#include "session.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *program;
static char directory[256];
static char data_home[300], home[300], list[400];

/* How many points the first drop gives depends on how far the piece has fallen before. */
static const char no_points[] = "Points              0";

enum { BOARD_LEFT = 29, BOARD_WIDTH = 20 }; /* in the full layout, 80 columns */

static void start_named(Session *session, const char *name, const char *seed, const char *more, const char *value)
{
    static char login[64];
    snprintf(login, sizeof login, "LOGNAME=%s", name);
    const char *const environment[] = {"TERM=xterm", data_home, home, login, NULL};
    const char *const arguments[] = {program, "--seed", seed, more, value, NULL};
    if (!session_start(session, arguments, environment, 80, 24)) {
        perror("a pseudo terminal cannot be used"); /* nothing below can work */
        exit(1);
    }
}

/* A game with the pieces O J Z T I L S in this order. */
static void start(Session *session, const char *more, const char *value)
{
    start_named(session, "mira", "2026", more, value);
}

static void finish(Session *session, int status)
{
    CHECK_NUMBER(session_wait_end(session), status);
    CHECK(session_settings_restored(session));
    CHECK(!session->screen.alternate);
    CHECK(session->screen.cursor);
    CHECK_NUMBER(session->screen.strange, 0);
    CHECK_CONTAINS(session_screen(session), "$ before the game"); /* the earlier text is back */
    session_close(session);
}

/* Leftmost and rightmost column of the letters of a piece on the board, counted in cells; -1 if there are none. */
static void find_piece(const Session *session, char letter, int *left, int *right)
{
    *left = *right = -1;
    for (int y = 0; y < 20; y++)
        for (int column = 0; column < 10; column++)
            if (session->screen.second[y][BOARD_LEFT + 2 * column] == letter) {
                if (*left < 0 || column < *left)
                    *left = column;
                if (column > *right)
                    *right = column;
            }
}

static bool wait_for_columns(Session *session, char letter, int left, int right)
{
    int is_left = 0, is_right = 0;
    for (int attempt = 0; attempt < 1000; attempt++) {
        find_piece(session, letter, &is_left, &is_right);
        if (is_left == left && is_right == right)
            return true;
        session_listen(session, 10);
    }
    printf("--- %c is in columns %d to %d, should be in %d to %d\n%s---\n", letter, is_left, is_right, left, right,
           session_screen(session));
    return false;
}

static void test_every_key(void)
{
    static const struct {
        const char *keys;
        int left, right;
    } moves[] = {
        {"j", 3, 4},      {"a", 2, 3}, {"\033[D", 1, 2}, {"\033OD", 0, 1}, {"j", 0, 1},
        {"l", 1, 2},      {"d", 2, 3}, {"\033[C", 3, 4}, {"JJ", 1, 2},     {"y\t0\033[5~l", 2, 3},
    };
    /* The J lies, stands, lies upside down and stands the other way round. */
    static const struct {
        const char *keys;
        int left, right;
    } turns[] = {
        {"k", 3, 4}, {"k", 3, 5}, {"z", 4, 5}, {"z", 3, 5}, {"x", 4, 5}, {"x", 3, 5}, {"\033[A", 3, 4}, {"\033[A", 3, 5},
    };
    Session session;

    check_case("every key");
    start(&session, "--ascii", NULL);
    CHECK(session_wait_for(&session, "T E T R I S"));
    CHECK(session.screen.alternate);
    CHECK(!session.screen.cursor);
    CHECK(!session_settings_restored(&session));
    CHECK(wait_for_columns(&session, 'O', 4, 5));
    for (size_t i = 0; i < sizeof moves / sizeof moves[0]; i++) {
        session_send(&session, moves[i].keys);
        CHECK(wait_for_columns(&session, 'O', moves[i].left, moves[i].right));
    }
    session_send(&session, "s");
    CHECK(session_wait_for(&session, "Points              1"));
    session_send(&session, "\033[B");
    CHECK(session_wait_for(&session, "Points              2"));

    session_send(&session, "c"); /* O goes into the hold, J comes */
    CHECK(wait_for_columns(&session, 'J', 3, 5));
    CHECK_CONTAINS(session_screen(&session), "\n  OOOO");
    session_send(&session, "s"); /* one row down, so that all of it is visible */
    CHECK(session_wait_for(&session, "Points              3"));
    for (size_t i = 0; i < sizeof turns / sizeof turns[0]; i++) {
        session_send(&session, turns[i].keys);
        CHECK(wait_for_columns(&session, 'J', turns[i].left, turns[i].right));
    }
    session_send(&session, "?");
    CHECK(session_wait_for(&session, "KEYS"));
    session_send(&session, "h");
    CHECK(session_wait_without(&session, "KEYS"));
    session_send(&session, "p");
    CHECK(session_wait_for(&session, "PAUSED"));
    CHECK(strstr(session_screen(&session), "JJ") == NULL);
    session_send(&session, "jjj "); /* means nothing during the pause */
    session_send(&session, "p");
    CHECK(session_wait_without(&session, "PAUSED"));
    CHECK(wait_for_columns(&session, 'J', 3, 5));
    session_send(&session, "  "); /* drop and settle */
    CHECK(wait_for_columns(&session, 'Z', 3, 5));
    CHECK(!session.screen.coloured);
    session_send(&session, "q");
    finish(&session, 0);
}

static void test_split_sequences(void)
{
    Session session;
    check_case("arrow keys in single bytes, lone Escape");
    start(&session, "--ascii", NULL);
    CHECK(wait_for_columns(&session, 'O', 4, 5));
    for (const char *at = "\033[D\033[D"; *at != '\0'; at++) {
        session_send_bytes(&session, at, 1);
        session_listen(&session, 10);
    }
    CHECK(wait_for_columns(&session, 'O', 2, 3));
    session_send(&session, "\033");
    session_listen(&session, 400);
    session_send(&session, "l"); /* not swallowed by the Escape */
    CHECK(wait_for_columns(&session, 'O', 3, 4));
    session_send(&session, "\003");
    finish(&session, 0);
}

static void test_other_keys(void)
{
    Session session;
    check_case("--keys");
    start(&session, "--keys", "123456");
    CHECK(session_wait_for(&session, "1 a left   move left"));
    CHECK_CONTAINS(session_screen(&session), "4          drop");
    CHECK(session.screen.coloured);
    session_send(&session, "q"); /* free now */
    session_send(&session, "5");
    CHECK(session_wait_for(&session, "PAUSED"));
    session_send(&session, "6");
    finish(&session, 0);
}

static void test_key_during_removal(void)
{
    Session session;
    check_case("a key while a completed row is shown");
    /* The first pieces are I, J, L and S. The first three side by side fill the lowest row. */
    start_named(&session, "row", "254", "--ascii", NULL);
    CHECK(wait_for_columns(&session, 'I', 3, 6));
    session_send(&session, "jjj  jjjjj");    /* I in columns 0 to 3 */
    CHECK(wait_for_columns(&session, 'J', 0, 2));
    session_send(&session, "llll  lllll  "); /* J in 4 to 6, L in 7 to 9 */
    CHECK(session_wait_for(&session, "Rows                1"));
    session_send(&session, "jj");
    CHECK(wait_for_columns(&session, 'S', 1, 3));
    session_send(&session, "q");
    finish(&session, 0);
}

static void test_pause_and_signals(void)
{
    Session session;
    check_case("pause, then Ctrl-C");
    start(&session, "--ascii", NULL);
    CHECK(session_wait_for(&session, "T E T R I S"));
    session_send(&session, "p");
    CHECK(session_wait_for(&session, "PAUSED"));
    const long written = session.written;
    session_listen(&session, 1000); /* longer than the time for one row */
    CHECK_NUMBER(session.written, written); /* nothing happens, so nothing is written */
    session_send(&session, "\003");
    finish(&session, 0);

    check_case("pause, then q");
    start(&session, "--ascii", NULL);
    session_send(&session, "p");
    CHECK(session_wait_for(&session, "PAUSED"));
    session_send(&session, "q");
    finish(&session, 0);

    static const int signals[] = {SIGTERM, SIGHUP, SIGINT, SIGQUIT, SIGUSR1, SIGALRM};
    for (size_t i = 0; i < 2 * (sizeof signals / sizeof signals[0]); i++) {
        char name[64];
        const bool paused = i % 2 != 0;
        snprintf(name, sizeof name, "signal %d%s", signals[i / 2], paused ? " during the pause" : "");
        check_case(name);
        start(&session, "--ascii", NULL);
        CHECK(session_wait_for(&session, "T E T R I S"));
        session_send(&session, " ");
        CHECK(session_wait_without(&session, no_points));
        if (paused) {
            session_send(&session, "p");
            CHECK(session_wait_for(&session, "PAUSED"));
        }
        kill(session.program, signals[i / 2]);
        CHECK_NUMBER(session_wait_end(&session), 0);
        CHECK_CONTAINS(session_screen(&session), "Game ended by a signal.");
        CHECK_CONTAINS(session_screen(&session), " points, 0 rows, level 1. Rank");
        CHECK(strstr(session_screen(&session), "mira: 0") == NULL);
        CHECK(session_settings_restored(&session));
        CHECK(!session.screen.alternate && session.screen.cursor);
        session_close(&session);
    }

    check_case("a crash leaves a usable terminal");
    start(&session, "--ascii", NULL);
    CHECK(session_wait_for(&session, "T E T R I S"));
    kill(session.program, SIGSEGV);
    finish(&session, 128 + SIGSEGV);
}

static void test_stop(void)
{
    Session session;
    check_case("Ctrl-Z and fg");
    start(&session, "--ascii", NULL);
    CHECK(wait_for_columns(&session, 'O', 4, 5));
    session_send(&session, "jj");
    CHECK(wait_for_columns(&session, 'O', 2, 3));
    session_send(&session, "\032");
    CHECK(session_wait_stopped(&session));
    CHECK(session_wait_for(&session, "$ stopped"));
    CHECK(session_settings_restored(&session));
    CHECK(!session.screen.alternate && session.screen.cursor);
    session_foreground(&session);
    CHECK(session_wait_for(&session, "PAUSED"));
    CHECK(session_wait_for(&session, "?          help")); /* the whole picture, down to the last line */
    CHECK(strstr(session_screen(&session), "$") == NULL); /* nothing of the shell on the board */
    CHECK(!session.screen.cursor);
    session_send(&session, "p");
    CHECK(wait_for_columns(&session, 'O', 2, 3));

    check_case("stopped by a signal that cannot be caught");
    kill(session.program, SIGSTOP);
    CHECK(session_wait_stopped(&session));
    session_foreground(&session);
    CHECK(session_wait_for(&session, "PAUSED"));
    session_send(&session, "q");
    finish(&session, 0);
}

static void test_sizes(void)
{
    Session session;
    check_case("other sizes");
    start(&session, "--ascii", NULL);
    CHECK(session_wait_for(&session, "T E T R I S"));
    session_resize(&session, 50, 22);
    CHECK(session_wait_without(&session, "T E T R I S"));
    CHECK(session_wait_for(&session, "? help"));
    CHECK_CONTAINS(session_screen(&session), "+--------------------+");
    session_resize(&session, 30, 10);
    CHECK(session_wait_for(&session, "needs 36x21"));
    CHECK_CONTAINS(session_screen(&session), "has 30x10");
    session_listen(&session, 200);
    session_resize(&session, 100, 30);
    CHECK(session_wait_for(&session, "PAUSED")); /* it does not run on behind the player's back */
    CHECK(session_wait_for(&session, "\n            T E T R I S")); /* in the middle */
    session.screen.strange = 0; /* what was on its way when the size changed does not count */
    session_send(&session, "p");
    CHECK(session_wait_without(&session, "PAUSED"));
    session_send(&session, "  p");
    CHECK(session_wait_for(&session, "PAUSED"));
    CHECK_NUMBER(session.screen.strange, 0); /* nothing beyond the edges */
    session_resize(&session, 5, 1);
    CHECK(session_wait_for(&session, "Pause"));
    session_send(&session, "q");
    CHECK_NUMBER(session_wait_end(&session), 0);
    CHECK(session_settings_restored(&session));
    session_close(&session);
}

static void test_game_over(void)
{
    Session session;
    char contents[4096] = "";
    check_case("game over: the result stays readable and is stored");
    unlink(list);
    start_named(&session, "Jo", "2026", "--level", "3");
    CHECK(session_wait_for(&session, "T E T R I S"));
    for (int i = 0; i < 24; i++)
        session_send(&session, " ");
    CHECK_NUMBER(session_wait_end(&session), 0);
    CHECK(session_settings_restored(&session));
    CHECK(!session.screen.alternate);
    const char *screen = session_screen(&session);
    CHECK_CONTAINS(screen, "Game over: there was no room for the next piece.");
    CHECK_CONTAINS(screen, "Rank 1 of the best 10.");
    CHECK_CONTAINS(screen, "Jo    <- new");
    CHECK(session.screen.coloured);
    session_close(&session);
    FILE *file = fopen(list, "r");
    CHECK(file != NULL);
    if (file != NULL) {
        contents[fread(contents, 1, sizeof contents - 1, file)] = '\0';
        fclose(file);
    }
    CHECK_CONTAINS(contents, "\tJo\n");

    check_case("the best result is shown in the next game");
    long long points = 0;
    CHECK(sscanf(contents, "tetris results 1\n%lld", &points) == 1 && points > 50);
    char best[64];
    snprintf(best, sizeof best, "Best   %14lld", points);
    start(&session, NULL, NULL);
    CHECK(session_wait_for(&session, best));
    session_send(&session, "q");
    finish(&session, 0);

    check_case("a list that cannot be written: the result is shown, status 1");
    start(&session, "--scores", "/dev/full");
    CHECK(session_wait_for(&session, "T E T R I S"));
    session_send(&session, " q");
    CHECK_NUMBER(session_wait_end(&session), 1);
    CHECK_CONTAINS(session_screen(&session), " points, 0 rows, level 1.");
    CHECK_CONTAINS(session_screen(&session), "> ");
    CHECK_CONTAINS(session_screen(&session), "the result was not stored: ");
    CHECK(session_settings_restored(&session));
    session_close(&session);

    check_case("without a list");
    start(&session, "--no-scores", NULL);
    CHECK(session_wait_for(&session, "T E T R I S"));
    session_send(&session, " q");
    CHECK_NUMBER(session_wait_end(&session), 0);
    CHECK_CONTAINS(session_screen(&session), " points, 0 rows, level 1.\n");
    CHECK(strstr(session_screen(&session), "Rank") == NULL);
    session_close(&session);
}

static void test_terminal_gone(void)
{
    Session session;
    struct stat before, after;
    check_case("the terminal disappears");
    CHECK(stat(list, &before) == 0);
    start_named(&session, "gone", "2026", NULL, NULL);
    CHECK(session_wait_for(&session, "T E T R I S"));
    session_send(&session, " ");
    CHECK(session_wait_without(&session, no_points));
    session_hang_up(&session);
    CHECK_NUMBER(session_wait_end(&session), 0);
    session_close(&session);
    CHECK(stat(list, &after) == 0 && after.st_ino != before.st_ino); /* the result is stored all the same */
}

static void test_many_games(void)
{
    enum { GAMES = 20 };
    static Session sessions[GAMES];
    check_case("20 games end at the same time");
    unlink(list);
    for (int i = 0; i < GAMES; i++) {
        char name[16];
        snprintf(name, sizeof name, "player %02d", i);
        start_named(&sessions[i], name, "2026", "--ascii", NULL);
    }
    for (int i = 0; i < GAMES; i++) {
        CHECK(session_wait_for(&sessions[i], "T E T R I S"));
        for (int row = 0; row < (i < 18 ? i : 18); row++) /* one point per row */
            session_send(&sessions[i], "s");
    }
    for (int i = 0; i < GAMES; i++)
        session_send(&sessions[i], "p");
    for (int i = 0; i < GAMES; i++)
        CHECK(session_wait_for(&sessions[i], "PAUSED"));
    for (int i = 0; i < GAMES; i++)
        session_send(&sessions[i], "q");
    for (int i = 0; i < GAMES; i++) {
        CHECK_NUMBER(session_wait_end(&sessions[i]), 0);
        session_close(&sessions[i]);
    }
    FILE *file = fopen(list, "r");
    CHECK(file != NULL);
    char line[256];
    int lines = 0, points = 0, previous = 1000000;
    if (file != NULL) {
        CHECK(fgets(line, sizeof line, file) != NULL);
        for (; fgets(line, sizeof line, file) != NULL; lines++) {
            CHECK(sscanf(line, "%d", &points) == 1 && points <= previous);
            previous = points;
        }
        fclose(file);
    }
    CHECK_NUMBER(lines, 10);
    CHECK_NUMBER(points, 10); /* 18 18 17 16 15 14 13 12 11 10 */
}

int main(int count, char **arguments)
{
    if (count != 2) {
        fprintf(stderr, "usage: terminal_test PROGRAM\n");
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
    snprintf(data_home, sizeof data_home, "XDG_DATA_HOME=%s", directory);
    snprintf(home, sizeof home, "HOME=%s", directory);
    snprintf(list, sizeof list, "%s/tetris/scores", directory);

    test_every_key();
    test_split_sequences();
    test_other_keys();
    test_key_during_removal();
    test_pause_and_signals();
    test_stop();
    test_sizes();
    test_game_over();
    test_terminal_gone();
    test_many_games();

    char command[600];
    snprintf(command, sizeof command, "rm -rf '%s'", directory);
    CHECK_NUMBER(system(command), 0);
    return check_finish();
}
