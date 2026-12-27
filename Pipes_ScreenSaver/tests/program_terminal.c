/* Tests of the program in a pseudo terminal. */
#include "program_tests.h"

#include "check.h"
#include "forecast.h"
#include "session.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define TRUE_COLOUR "LC_ALL=C.UTF-8 COLORTERM=truecolor"

static double seconds(void)
{
    struct timespec time;
    (void)clock_gettime(CLOCK_MONOTONIC, &time);
    return (double)time.tv_sec + (double)time.tv_nsec / 1e9;
}

/* Waits for the end and checks how it was and what is left of the program. */
static void expect_end(struct session *session, int status)
{
    if (CHECK(session_ended(session)))
        CHECK_NUMBER(session->status, status);
    CHECK_TEXT(session->errors, "");
    session_check_restored(session);
    session_finish(session);
}

/* Every picture on the terminal is the one that --print would write. */
void test_pictures(void)
{
    static const struct {
        const char *arguments;
        int columns, rows;
    } runs[] = {
        { "--seed 1 --delay 1 --frames 300", 80, 24 },
        { "--seed 2 --delay 1 --frames 300 --fill 100 --pipes 30 --cross join --style light", 50, 20 },
        { "--seed 3 --delay 1 --frames 200 --fill 100 --turn 100 --style double --bold", 40, 30 },
        { "--seed 4 --delay 1 --frames 100 --fill 100 --pipes 1000 --color random", 300, 90 },
        { "--seed 5 --delay 1 --frames 300 --fill 100", 1, 1 },
        { "--seed 6 --delay 1 --frames 300 --fill 100", 1, 50 },
        { "--seed 7 --delay 1 --frames 300 --fill 100 --cross join", 50, 1 },
        { "--seed 8 --delay 1 --frames 200 --style round --color ffffff --variance 255", 80, 24 },
        { "--seed 9 --delay 1 --frames 200 --style ascii --warmup 500", 80, 24 },
        { "--seed 10 --delay 5 --frames 60 --fill 50", 10, 5 }, /* some rounds */
    };

    for (size_t i = 0; i < sizeof runs / sizeof runs[0]; ++i) {
        struct forecast forecast;
        struct session session;
        const struct launch launch = {
            .arguments = runs[i].arguments, .environment = TRUE_COLOUR,
            .columns = runs[i].columns, .rows = runs[i].rows,
            .on_picture = forecast_check, .data = &forecast,
        };

        check_case("%s at %dx%d", runs[i].arguments, runs[i].columns, runs[i].rows);
        forecast_start(&forecast, runs[i].arguments, STYLE_HEAVY, PALETTE_24BIT, runs[i].columns, runs[i].rows);
        session_start(&session, &launch);
        CHECK(session_ended(&session));
        CHECK(session.screen.pictures >= 40);

        /* The last picture is the last different one of all that were asked for. */
        CHECK(forecast.pictures <= forecast.options.player.frames);
        while (forecast.pictures < forecast.options.player.frames && !forecast.failed) {
            forecast_step(&forecast);
            CHECK(memcmp(forecast.before.cells, forecast.plumbing.picture.cells,
                         picture_places(&forecast.before) * sizeof(struct cell)) == 0);
        }
        expect_end(&session, 0);
        forecast_free(&forecast);
    }
}

void test_colour_modes(void)
{
    static const struct {
        const char *arguments, *environment;
        enum palette palette;
        enum style style;
    } runs[] = {
        { "", "LC_ALL=C.UTF-8 TERM=xterm-256color", PALETTE_256, STYLE_HEAVY },
        { "", "LC_ALL=C TERM=xterm", PALETTE_16, STYLE_ASCII },
        { "", "LANG=C.UTF-8", PALETTE_16, STYLE_HEAVY }, /* without TERM */
        { "", "LC_ALL=C TERM=xterm COLORTERM=24bit", PALETTE_24BIT, STYLE_ASCII },
        { "", "LC_ALL=C TERM=dumb COLORTERM=24bit", PALETTE_NONE, STYLE_ASCII },
        { "", "LC_ALL=C TERM=vt100", PALETTE_NONE, STYLE_ASCII },
        { "", "LC_ALL=C TERM=xterm-256color NO_COLOR=1", PALETTE_NONE, STYLE_ASCII },
        { "", "LC_ALL=C TERM=xterm-256color NO_COLOR=", PALETTE_256, STYLE_ASCII },
        { "--colors 16", "LC_ALL=C TERM=xterm-256color NO_COLOR=1", PALETTE_16, STYLE_ASCII },
        { "--colors none --bold", "LC_ALL=C COLORTERM=truecolor", PALETTE_NONE, STYLE_ASCII },
    };

    for (size_t i = 0; i < sizeof runs / sizeof runs[0]; ++i) {
        char arguments[120];
        struct forecast forecast;
        struct session session;
        const struct launch launch = {
            .arguments = arguments, .environment = runs[i].environment, .columns = 60, .rows = 20,
            .on_picture = forecast_check, .data = &forecast,
        };

        check_case("%s with %s", runs[i].arguments, runs[i].environment);
        (void)snprintf(arguments, sizeof arguments, "--seed 1 --delay 1 --frames 50 %s", runs[i].arguments);
        forecast_start(&forecast, arguments, runs[i].style, runs[i].palette, 60, 20);
        session_start(&session, &launch);
        CHECK(session_ended(&session));
        CHECK(session.screen.pictures > 30);
        CHECK((session.screen.colour_sequences == 0) == (runs[i].palette == PALETTE_NONE));
        expect_end(&session, 0);
        forecast_free(&forecast);
    }
}

static void start(struct session *session, const char *arguments, int columns, int rows)
{
    const struct launch launch = {
        .arguments = arguments, .environment = TRUE_COLOUR, .columns = columns, .rows = rows
    };
    session_start(session, &launch);
}

void test_ways_out(void)
{
    static const int signals[] = { SIGTERM, SIGINT, SIGHUP, SIGQUIT };
    struct session session;

    for (int i = 0; i < 4; ++i) {
        /* early, in the middle of many pictures, and during a long wait */
        static const char *const arguments[] = { "--delay 10000", "--delay 1", "--delay 10000" };
        for (int k = 0; k < 3; ++k) {
            check_case("signal %d, %s", signals[i], arguments[k]);
            start(&session, arguments[k], 200, 50);
            CHECK(session_clearing(&session, 1));
            if (k > 0)
                session_listen(&session, 60);
            session_signal(&session, signals[i]);
            expect_end(&session, 128 + signals[i]);
        }
    }
    check_case("%s", "--frames");
    start(&session, "--frames 20 --delay 1", 80, 24);
    expect_end(&session, 0);
    check_case("%s", "--time");
    start(&session, "--time 0.2 --delay 1", 80, 24);
    expect_end(&session, 0);
}

void test_limits(void)
{
    struct session session;
    double begin = seconds();

    /* The time is the shorter limit, though a picture stays for 10 seconds. */
    start(&session, "--time 0.4 --delay 10000", 80, 24);
    expect_end(&session, 0);
    CHECK(seconds() - begin >= 0.4 && seconds() - begin < 9);

    /* 20 pictures of 15 milliseconds: the last one stays as long as the others. */
    begin = seconds();
    start(&session, "--frames 20 --seed 1", 30, 5);
    CHECK(session_ended(&session));
    CHECK_NUMBER(session.screen.pictures, 20);
    CHECK(seconds() - begin >= 0.3);
    expect_end(&session, 0);
}

void test_quit_keys(void)
{
    static const char *const keys[] = { "q", "Q", "\033", "\x03" };

    for (int i = 0; i < 4; ++i) {
        struct session session;
        double begin;

        check_case("key %d", keys[i][0]);
        start(&session, "--delay 10000", 80, 24);
        CHECK(session_clearing(&session, 1));
        begin = seconds();
        session_keys(&session, keys[i]);
        expect_end(&session, 0);
        CHECK(seconds() - begin < 5); /* and not after the 10 seconds */
    }
}

/* Types a sequence in two pieces, quickly enough to be one key. False if this
 * machine was too slow for that. */
static bool type_pieces(struct session *session, const char *first, const char *second)
{
    double begin = seconds();
    session_keys(session, first);
    session_listen(session, 10);
    session_keys(session, second);
    return seconds() - begin < 0.04;
}

void test_harmless_keys(void)
{
    static const char keys[] =
        "abdxyz 0123\r\t\x7F\x01\x1C"
        "\033[A\033[B\033OA\033[1;5C\033[15~\033[3~\033q\033\033[D"
        "\033O2Q\033O5Q\033[[B\033[23$\033\r\033\x01"
        "\033[200~quit Q \033 p\x1A\033[201~"
        "\033[M qq\033[<0;5;5M\033[<0;5;5m\033[32;5;5M\033[I\033[O\033]11;rgb:qq\033\\ ";
    struct session session;
    struct forecast forecast;
    const struct launch launch = {
        .arguments = "--seed 3 --delay 5 --fill 100", .environment = TRUE_COLOUR, .columns = 60, .rows = 20,
        .on_picture = forecast_check, .data = &forecast,
    };

    forecast_start(&forecast, launch.arguments, STYLE_HEAVY, PALETTE_24BIT, 60, 20);
    session_start(&session, &launch);
    CHECK(session_pictures(&session, 5));
    /* The two spaces in it are pause and going on. */
    session_type(&session, keys, sizeof keys - 1);
    CHECK(session_pictures(&session, 20));
    CHECK(!session.ended);
    /* In several pieces at the most awkward places. */
    session_keys(&session, "\033[200~q");
    session_listen(&session, 100);
    session_keys(&session, "Q\033[201~");
    CHECK(session_pictures(&session, 20));
    CHECK(!session.ended);
    session_keys(&session, "q");
    expect_end(&session, 0);
    forecast_free(&forecast);

    for (int attempt = 0; attempt < 20; ++attempt) {
        start(&session, "--delay 5 --fill 100", 60, 20);
        CHECK(session_pictures(&session, 2));
        bool quick = type_pieces(&session, "\033", "[A") && type_pieces(&session, "\033[1;", "5A");
        session_listen(&session, 200);
        bool running = !session.ended;
        if (running)
            session_keys(&session, "q");
        expect_end(&session, 0);
        if (quick) {
            CHECK(running);
            return;
        }
    }
    printf("    the machine is too slow to test a key in two pieces\n");
}

void test_any_key(void)
{
    static const char *const keys[] = { "x", " ", "+", "\x1A", "\033", "\033[A", "\033OP", "\xC3\xA9", "\r",
                                        "\033\r", "\033O2Q", "\033[23$", "\033P" };
    struct session session;

    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        check_case("key %d", (int)i);
        start(&session, "--any-key --delay 10000", 80, 24);
        CHECK(session_clearing(&session, 1));
        session_keys(&session, keys[i]);
        expect_end(&session, 0);
    }
    check_case("%s", "no keys");
    start(&session, "--any-key --delay 5", 80, 24);
    CHECK(session_pictures(&session, 2));
    session_keys(&session, "\033[200~text\033[201~\033[M  !\033[<0;5;5M");
    session_listen(&session, 200);
    CHECK(!session.ended);
    session_keys(&session, "x");
    expect_end(&session, 0);
}

/* Listens until nothing has come for a while. */
static void wait_for_silence(struct session *session)
{
    size_t bytes;
    int silent = 0;

    for (int i = 0; i < 200 && silent < 3; ++i) {
        bytes = session->screen.bytes;
        session_listen(session, 100);
        silent = session->screen.bytes == bytes && !session->screen.in_picture ? silent + 1 : 0;
    }
    CHECK(silent == 3);
}

void test_pause(void)
{
    struct session session;
    struct forecast forecast;
    const char *arguments = "--seed 6 --delay 5 --pipes 3 --fill 100 --warmup 20";

    forecast_start(&forecast, arguments, STYLE_HEAVY, PALETTE_24BIT, 100, 30);
    start(&session, arguments, 100, 30);
    CHECK(session_pictures(&session, 30));
    session_keys(&session, " ");
    wait_for_silence(&session);
    CHECK(forecast_find(&forecast, &session.screen, 2000));

    /* In a new size there is a first picture, without --warmup, but nothing moves.
     * Harmless keys change nothing. */
    session_keys(&session, "x\033[A+-");
    session_window(&session, 40, 10);
    CHECK(session_clearing(&session, 2));
    wait_for_silence(&session);
    forecast_window(&forecast, 40, 10);
    CHECK(forecast_find(&forecast, &session.screen, 1));
    session_window(&session, 100, 30);
    CHECK(session_clearing(&session, 3));
    wait_for_silence(&session);
    forecast_window(&forecast, 100, 30);
    CHECK(forecast_find(&forecast, &session.screen, 1));

    /* It goes on with the very next picture. */
    session.screen.on_picture = forecast_check;
    session.screen.data = &forecast;
    session_keys(&session, "p");
    CHECK(session_pictures(&session, 30));
    session_keys(&session, "  p"); /* on, off, on: paused */
    wait_for_silence(&session);
    session_keys(&session, "q");
    expect_end(&session, 0);
    forecast_free(&forecast);
}

/* The key c. */
void test_new_beginning(void)
{
    const char *arguments = "--seed 11 --delay 5 --pipes 3 --fill 100";
    struct session session;
    struct forecast forecast;

    forecast_start(&forecast, arguments, STYLE_HEAVY, PALETTE_24BIT, 60, 20);
    start(&session, arguments, 60, 20);
    CHECK(session_pictures(&session, 50));
    session_keys(&session, "p");
    wait_for_silence(&session);
    CHECK(forecast_find(&forecast, &session.screen, 5000));

    /* In a pause there is one new picture for each key, and the pause goes on. */
    for (int i = 0; i < 3; ++i) {
        long pictures = session.screen.pictures;
        check_case("beginning %d in a pause", i);
        session_keys(&session, "c");
        wait_for_silence(&session);
        CHECK_NUMBER(session.screen.pictures, pictures + 1);
        plumbing_again(&forecast.plumbing);
        CHECK(forecast_find(&forecast, &session.screen, 1));
        CHECK_NUMBER(forecast.plumbing.rounds, i + 2);
    }

    /* While it runs. */
    check_case("%s", "without a pause");
    session_keys(&session, "p");
    CHECK(session_pictures(&session, 50));
    session_keys(&session, "c");
    session_listen(&session, 50);
    session_keys(&session, "p");
    wait_for_silence(&session);
    plumbing_again(&forecast.plumbing);
    CHECK(forecast_find(&forecast, &session.screen, 5000));
    CHECK_NUMBER(forecast.plumbing.rounds, 5);
    session_keys(&session, "q");
    expect_end(&session, 0);
    forecast_free(&forecast);
}

/* Listens until the picture that ends a round is on the screen. */
static void wait_for_full(struct session *session, struct forecast *forecast)
{
    for (int i = 0; i < 1000 && !plumbing_full(&forecast->plumbing); ++i)
        if (!CHECK(session_pictures(session, 1)))
            break;
    CHECK(plumbing_full(&forecast->plumbing));
}

void test_full_window(void)
{
    struct session session;
    struct forecast forecast;
    const struct launch launch = {
        .arguments = "--seed 12 --delay 5 --fill 20", .environment = TRUE_COLOUR, .columns = 20, .rows = 10,
        .on_picture = forecast_check, .data = &forecast,
    };

    /* The last picture of a round stays for a second, then a new round begins. */
    forecast_start(&forecast, launch.arguments, STYLE_HEAVY, PALETTE_24BIT, 20, 10);
    session_start(&session, &launch);
    for (int i = 1; i <= 2; ++i) {
        check_case("round %d", i);
        wait_for_full(&session, &forecast);
        CHECK_NUMBER(forecast.plumbing.covered, 40);
        double begin = seconds();
        CHECK(session_pictures(&session, 1));
        CHECK(seconds() - begin >= 0.9); /* we may have noticed the full one late */
        CHECK_NUMBER(forecast.plumbing.rounds, i + 1);
    }

    /* Keys work in this second. This machine can be slow for a moment, but a
     * program that waits would be late every time. */
    static const char *const keys[] = { "c", "q", "\x03", "\033" };
    for (int i = 0; i < 4; ++i) {
        double best = 10;
        check_case("key %d in a full window", keys[i][0]);
        for (int attempt = 0; attempt < 10 && best > 0.1; ++attempt) {
            if (session.ended) {
                expect_end(&session, 0);
                forecast_free(&forecast);
                forecast_start(&forecast, launch.arguments, STYLE_HEAVY, PALETTE_24BIT, 20, 10);
                session_start(&session, &launch);
            }
            wait_for_full(&session, &forecast);
            double begin = seconds();
            session_keys(&session, keys[i]);
            CHECK(i == 0 ? session_pictures(&session, 1) : session_ended(&session));
            double time = seconds() - begin;
            best = time < best ? time : best;
        }
        CHECK(best <= 0.1);
    }
    expect_end(&session, 0);
    forecast_free(&forecast);

    /* 400 milliseconds fit twice into the second. Every picture is full here. */
    check_case("%s", "a long delay");
    double begin = seconds();
    start(&session, "--delay 400 --fill 1 --frames 2", 10, 10);
    CHECK(session_ended(&session));
    CHECK_NUMBER(session.screen.pictures, 2);
    CHECK(seconds() - begin >= 1.6);
    expect_end(&session, 0);
}

void test_speed_keys(void)
{
    struct session session;
    char many[100];

    /* From 10 seconds to 1 millisecond: 42 steps of a fifth. */
    start(&session, "--delay 10000 --fill 100", 80, 24);
    CHECK(session_clearing(&session, 1));
    memset(many, '+', sizeof many);
    session_type(&session, many, sizeof many);
    CHECK(session_pictures(&session, 200));

    /* And back. The slowest speed is a limit, so nothing comes for a while. */
    memset(many, '-', sizeof many);
    session_type(&session, many, sizeof many);
    wait_for_silence(&session);
    memset(many, '+', sizeof many);
    session_type(&session, many, sizeof many);
    CHECK(session_pictures(&session, 50));
    session_keys(&session, "q");
    expect_end(&session, 0);
}

void test_many_keys(void)
{
    /* 256 waiting bytes are a number that fits badly into one byte. */
    static const int amounts[] = { 0, 1, 255, 256, 5000, 20000 };
    static char keys[20001];

    for (size_t i = 0; i < sizeof amounts / sizeof amounts[0]; ++i) {
        struct session session;
        double begin;

        check_case("%d letters and Ctrl-C", amounts[i]);
        start(&session, "--delay 10000", 80, 24);
        CHECK(session_clearing(&session, 1));
        memset(keys, 'a', sizeof keys);
        keys[amounts[i]] = '\x03';
        begin = seconds();
        session_type(&session, keys, (size_t)amounts[i] + 1);
        expect_end(&session, 0);
        CHECK(seconds() - begin < 5);
    }
}

/* Ctrl-S must not freeze the picture, and Ctrl-Q means nothing. */
void test_flow_control(void)
{
    struct session session;

    start(&session, "--delay 2 --fill 100", 80, 24);
    CHECK(session_pictures(&session, 3));
    session_keys(&session, "\x13");
    CHECK(session_pictures(&session, 50));
    session_keys(&session, "\x13\x11\x13");
    CHECK(session_pictures(&session, 50));
    session_keys(&session, "\x03");
    expect_end(&session, 0);
}

void test_window(void)
{
    static const int sizes[][2] = { { 120, 40 }, { 40, 10 }, { 1, 1 }, { 300, 90 }, { 1, 90 }, { 300, 1 }, { 300, 90 } };
    const char *arguments = "--seed 9 --delay 5 --pipes 5 --fill 100";
    struct session session;
    struct forecast forecast;

    forecast_start(&forecast, arguments, STYLE_HEAVY, PALETTE_24BIT, 300, 90);
    forecast_step(&forecast); /* the round that the first change ends */
    start(&session, arguments, 300, 90);
    CHECK(session_pictures(&session, 20));
    for (int i = 0; i < 7; ++i) {
        int columns = sizes[i][0], rows = sizes[i][1];
        check_case("change to %dx%d", columns, rows);
        session_window(&session, columns, rows);
        CHECK(session_clearing(&session, i + 2));
        CHECK(session_pictures(&session, 20));
        CHECK(session_between(&session));
        forecast_window(&forecast, columns, rows);
        CHECK(forecast_find(&forecast, &session.screen, 5000));
        CHECK_NUMBER(forecast.plumbing.rounds, i + 2);
    }
    session_keys(&session, "q");
    expect_end(&session, 0);
    forecast_free(&forecast);
}

/* Somebody pulls at the edge of the window. */
void test_window_storm(void)
{
    const char *arguments = "--seed 10 --delay 3 --fill 100";
    struct session session;
    struct random random = random_start(1);
    struct forecast forecast;

    start(&session, arguments, 200, 60);
    CHECK(session_pictures(&session, 5));
    session.screen.changing = true;
    for (int i = 0; i < 300; ++i) {
        session_window(&session, random_between(&random, 1, 200), random_between(&random, 1, 60));
        session_listen(&session, i % 10 == 0 ? 20 : 1);
    }
    session_window(&session, 77, 33);
    session_keys(&session, "p");
    wait_for_silence(&session);
    CHECK_NUMBER(session.screen.columns, 77);
    CHECK_NUMBER(session.screen.rows, 33);
    forecast_start(&forecast, arguments, STYLE_HEAVY, PALETTE_24BIT, 77, 33);
    CHECK(forecast_search(&forecast, &session.screen, 310, 1000));
    session.screen.changing = false;
    CHECK(!session.ended);
    session_keys(&session, "q");
    expect_end(&session, 0);
    forecast_free(&forecast);
}

void test_window_unknown(void)
{
    static const struct {
        const char *environment;
        int columns, rows, expected_columns, expected_rows;
    } cases[] = {
        { "LC_ALL=C.UTF-8 COLORTERM=24bit", 0, 0, 80, 24 },
        { "LC_ALL=C.UTF-8 COLORTERM=24bit LINES=12 COLUMNS=33", 0, 0, 33, 12 },
        { "LC_ALL=C.UTF-8 COLORTERM=24bit LINES=0 COLUMNS=-5", 0, 0, 80, 24 },
        { "LC_ALL=C.UTF-8 COLORTERM=24bit LINES=9x COLUMNS=99999999999999999999", 0, 0, 80, 24 },
        { "LC_ALL=C.UTF-8 COLORTERM=24bit LINES=12 COLUMNS=33", 50, 0, 50, 12 },
        { "LC_ALL=C.UTF-8 COLORTERM=24bit LINES=12 COLUMNS=33", 50, 20, 50, 20 },
    };

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const char *arguments = "--seed 3 --delay 1 --frames 60 --style heavy";
        struct session session;
        struct forecast forecast;
        const struct launch launch = {
            .arguments = arguments, .environment = cases[i].environment,
            .columns = cases[i].columns, .rows = cases[i].rows,
            .screen_columns = cases[i].expected_columns, .screen_rows = cases[i].expected_rows,
            .on_picture = forecast_check, .data = &forecast,
        };

        check_case("%dx%d with %s", cases[i].columns, cases[i].rows, cases[i].environment);
        forecast_start(&forecast, arguments, STYLE_HEAVY, PALETTE_24BIT, cases[i].expected_columns, cases[i].expected_rows);
        session_start(&session, &launch);
        CHECK(session_ended(&session));
        CHECK(session.screen.pictures > 40);
        expect_end(&session, 0);
        forecast_free(&forecast);
    }
}

void test_suspend(void)
{
    const char *arguments = "--seed 4 --delay 5 --fill 100";
    struct session session;
    struct forecast forecast;

    forecast_start(&forecast, arguments, STYLE_HEAVY, PALETTE_24BIT, 80, 24);
    start(&session, arguments, 80, 24);
    for (int i = 1; i <= 4; ++i) {
        check_case("stop %d", i);
        CHECK(session_pictures(&session, 10));
        if (i % 2 == 1)
            session_keys(&session, "\x1A");
        else
            session_signal(&session, SIGTSTP);
        CHECK(session_stopped(&session, i));
        session_listen(&session, 50);
        session_check_restored(&session);
        if (i == 3) /* while it is stopped */
            session_window(&session, 60, 20);
        session_continue(&session, true);
        CHECK(session_clearing(&session, i + 1));
        CHECK(session_pictures(&session, 10));
        CHECK(session_between(&session));
        if (i == 3)
            forecast_window(&forecast, 60, 20);
        CHECK(forecast_find(&forecast, &session.screen, 5000));
    }
    session_keys(&session, "\x1A");
    CHECK(session_stopped(&session, 5));
    session_signal(&session, SIGTERM); /* `kill` while it is stopped */
    session_continue(&session, false);
    expect_end(&session, 128 + SIGTERM);
    forecast_free(&forecast);

    /* A key that was typed together with Ctrl-Z ends the program before it has
     * written anything again. Then there is nothing to put back, and most of all
     * no first screen, which would move the cursor. */
    check_case("%s", "q after Ctrl-Z");
    start(&session, "--delay 5", 80, 24);
    CHECK(session_pictures(&session, 1));
    session_keys(&session, "\x1Aq");
    CHECK(session_stopped(&session, 1));
    session_listen(&session, 50);
    size_t bytes = session.screen.bytes;
    session_continue(&session, true);
    CHECK(session_ended(&session));
    CHECK(session.screen.bytes == bytes || session.screen.clearings == 2);
    expect_end(&session, 0);

    /* The time limit does not run while the program is stopped. */
    check_case("%s", "time limit");
    start(&session, "--time 2 --delay 5", 80, 24);
    CHECK(session_pictures(&session, 1));
    session_keys(&session, "\x1A");
    CHECK(session_stopped(&session, 1));
    session_listen(&session, 2100);
    session_continue(&session, true);
    CHECK(session_pictures(&session, 10));
    CHECK(!session.ended);
    expect_end(&session, 0);
}

void test_background(void)
{
    const struct launch launch = {
        .arguments = "--delay 5 --fill 100", .environment = TRUE_COLOUR, .columns = 80, .rows = 24, .background = true
    };
    struct session session;

    session_start(&session, &launch);
    CHECK(session_stopped(&session, 1));
    session_listen(&session, 50);
    CHECK_NUMBER(session.screen.bytes, 0);
    session_check_modes(&session);
    session_continue(&session, true);
    CHECK(session_pictures(&session, 10));
    session_keys(&session, "q");
    expect_end(&session, 0);

    check_case("%s", "killed before it was in the foreground");
    session_start(&session, &launch);
    CHECK(session_stopped(&session, 1));
    session_signal(&session, SIGTERM);
    session_continue(&session, false);
    CHECK(session_ended(&session));
    CHECK_NUMBER(session.status, 128 + SIGTERM);
    CHECK_NUMBER(session.screen.bytes, 0);
    session_check_modes(&session);
    session_finish(&session);
}

/* SIGSTOP cannot be caught, so the program cannot put anything back. */
void test_surprising_stop(void)
{
    struct session session;
    struct termios prompt;

    start(&session, "--delay 5 --fill 100", 80, 24);
    CHECK(session_pictures(&session, 5));
    session_signal(&session, SIGSTOP);
    CHECK(session_stopped(&session, 1));
    session_listen(&session, 50);
    /* The shell sets the terminal up for itself, */
    CHECK(tcsetattr(session.other_end, TCSANOW, &session.modes) == 0);
    session_continue(&session, true);
    /* and the program for itself again. */
    CHECK(session_clearing(&session, 2));
    CHECK(session_pictures(&session, 10));
    session_keys(&session, "q");
    expect_end(&session, 0);

    /* Without a change of the modes the first ones are still known. */
    check_case("%s", "modes unchanged");
    start(&session, "--delay 5 --fill 100", 80, 24);
    CHECK(session_pictures(&session, 5));
    session_signal(&session, SIGSTOP);
    CHECK(session_stopped(&session, 1));
    session_continue(&session, true);
    CHECK(session_clearing(&session, 2));
    session_keys(&session, "q");
    expect_end(&session, 0);

    /* `kill` in the background: the modes that the shell needs stay. */
    check_case("%s", "killed in the background");
    start(&session, "--delay 5 --fill 100", 80, 24);
    CHECK(session_pictures(&session, 5));
    session_signal(&session, SIGSTOP);
    CHECK(session_stopped(&session, 1));
    prompt = session.modes;
    prompt.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    /* Writing from the background now stops a program, unless it prevents that. */
    prompt.c_lflag |= TOSTOP;
    CHECK(tcsetattr(session.other_end, TCSANOW, &prompt) == 0);
    session_continue(&session, false);
    CHECK(session_stopped(&session, 2)); /* `bg` does not help it */
    session_signal(&session, SIGTERM);
    session_continue(&session, false);
    CHECK(session_ended(&session));
    CHECK_NUMBER(session.status, 128 + SIGTERM);
    struct termios after;
    CHECK(tcgetattr(session.other_end, &after) == 0);
    CHECK(after.c_lflag == prompt.c_lflag);
    CHECK(!session.flags_changed && !session.screen.other && session.screen.cursor_visible);
    session_finish(&session);
}

void test_no_input(void)
{
    static const enum input inputs[] = { INPUT_NOTHING, INPUT_CLOSED };

    for (int i = 0; i < 2; ++i) {
        struct session session;
        struct launch launch = {
            .arguments = "--delay 100 --time 1.5", .environment = TRUE_COLOUR,
            .columns = 80, .rows = 24, .input = inputs[i],
        };

        check_case("input %d, time limit", i);
        session_start(&session, &launch);
        CHECK(session_ended(&session));
        CHECK(session.screen.pictures >= 5);
        CHECK(session.processor_time < 750); /* a busy loop would need twice as much */
        expect_end(&session, 0);

        /* There are no keys, but the terminal still turns Ctrl-Z and Ctrl-C into
         * signals. */
        check_case("input %d, signals", i);
        launch.arguments = "--delay 5 --fill 100";
        session_start(&session, &launch);
        CHECK(session_pictures(&session, 5));
        session_keys(&session, "q x");
        CHECK(session_pictures(&session, 20));
        session_keys(&session, "\x1A");
        CHECK(session_stopped(&session, 1));
        session_listen(&session, 50);
        session_check_restored(&session);
        session_continue(&session, true);
        CHECK(session_clearing(&session, 2));
        CHECK(session_pictures(&session, 5));
        session_keys(&session, "\x03");
        expect_end(&session, 128 + SIGINT);
    }
}

void test_no_terminal(void)
{
    static const char *const commands[] = {
        "'%s' --delay 5 2>&1 >/dev/null; echo status $?",
        "'%s' --delay 5 2>&1 >&-; echo status $?",
        "exec 3>&1; { '%s' --delay 5 2>&3; echo status $? >&3; } | wc -c",
    };

    for (int i = 0; i < 3; ++i) {
        char line[1200], text[300];
        check_case("command %d", i);
        (void)snprintf(line, sizeof line, commands[i], program_file);
        FILE *result = popen(line, "r");
        if (!CHECK(result != NULL))
            return;
        size_t size = fread(text, 1, sizeof text - 1, result);
        text[size] = '\0';
        (void)pclose(result);
        CHECK(strstr(text, "standard output is not a terminal") != NULL);
        CHECK(strstr(text, "status 1\n") != NULL);
        CHECK(i != 2 || strstr(text, "\n0\n") != NULL || strncmp(text, "0\n", 2) == 0); /* no bytes for wc */
    }
}

void test_hang_up(void)
{
    static const char *const arguments[] = { "--delay 1", "--delay 200", "--delay 1" };

    for (int i = 0; i < 3; ++i) {
        struct session session;
        check_case("case %d", i);
        start(&session, arguments[i], 80, 24);
        CHECK(session_pictures(&session, 2));
        if (i == 2) { /* also in a pause, when nothing is written */
            session_keys(&session, " ");
            wait_for_silence(&session);
        }
        session_hang_up(&session);
        CHECK(session_ended(&session));
        /* It learns that from the signal, or because writing fails. */
        CHECK(session.status == 1 || session.status == 128 + SIGHUP);
        if (session.status == 1)
            CHECK(strstr(session.errors, "writing to the terminal failed") != NULL);
        session.screen.in_picture = false;
        session_finish(&session);
    }
}

/* The terminal does not read for a while. */
void test_slow_reader(void)
{
    struct session session;
    struct forecast forecast;
    const struct launch launch = {
        .arguments = "--seed 12 --delay 1 --pipes 1000 --fill 100", .environment = TRUE_COLOUR,
        .columns = 200, .rows = 60, .on_picture = forecast_check, .data = &forecast,
    };

    forecast_start(&forecast, launch.arguments, STYLE_HEAVY, PALETTE_24BIT, 200, 60);
    session_start(&session, &launch);
    CHECK(session_pictures(&session, 5));
    for (int i = 0; i < 3; ++i) {
        session.deaf = true;
        session_listen(&session, 200);
        session.deaf = false;
        CHECK(session_pictures(&session, 5)); /* complete and in order */
    }
    session.deaf = true;
    session_listen(&session, 200);
    session_keys(&session, "q");
    session_listen(&session, 50);
    session.deaf = false;
    /* The picture that was on its way is cut off. */
    session.screen.on_picture = NULL;
    expect_end(&session, 0);
    forecast_free(&forecast);
}

/* The terminal does not read at all any more. The program tries to write the last
 * bytes for a second. Sometimes the system still has room for them, and it ends
 * at once; that is no test. */
void test_dead_reader(void)
{
    bool tried = false;

    for (int attempt = 0; attempt < 20 && !tried; ++attempt) {
        struct session session;
        double begin;

        start(&session, "--delay 1 --pipes 1000 --fill 100", 200, 60);
        CHECK(session_pictures(&session, 5));
        session.deaf = true;
        session_listen(&session, 200);
        begin = seconds();
        session_keys(&session, "q");
        CHECK(session_ended(&session));
        tried = seconds() - begin >= 0.9;
        CHECK_NUMBER(session.status, 0);
        session_check_modes(&session);
        session_finish(&session);
    }
    CHECK(tried);
}

void test_locale(void)
{
    struct session session;
    struct launch launch = {
        .arguments = "--style light --delay 5", .environment = "LC_ALL=C", .columns = 80, .rows = 24
    };

    session_start(&session, &launch);
    CHECK(session_ended(&session));
    CHECK_NUMBER(session.status, 1);
    CHECK_NUMBER(session.screen.bytes, 0);
    CHECK(strstr(session.errors, "UTF-8") != NULL);
    session_check_modes(&session);
    session_finish(&session);

    /* These two work everywhere. */
    static const char *const good[] = { "--frames 20 --delay 5 --seed 1", "--frames 20 --delay 5 --seed 1 --style ascii" };
    for (int i = 0; i < 2; ++i) {
        struct forecast forecast;
        launch.arguments = good[i];
        launch.on_picture = forecast_check;
        launch.data = &forecast;
        forecast_start(&forecast, good[i], STYLE_ASCII, PALETTE_16, 80, 24);
        session_start(&session, &launch);
        CHECK(session_ended(&session));
        CHECK_NUMBER(session.screen.pictures, 20);
        expect_end(&session, 0);
        forecast_free(&forecast);
    }
}

/* Sanitizers reserve far more memory than any limit for a test allows. */
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(memory_sanitizer) || __has_feature(thread_sanitizer)
#define SANITIZED 1
#endif
#endif
#ifndef SANITIZED
#define SANITIZED 0
#endif

void test_no_memory(void)
{
    static const char message[] = PROGRAM_NAME ": not enough memory\n";
    struct launch launch = {
        .arguments = "--delay 5 --fill 100", .environment = TRUE_COLOUR, .columns = 1900, .rows = 1900,
        .memory = 20000000,
    };
    struct session session;

    if (SANITIZED) {
        printf("    not possible with sanitizers\n");
        return;
    }
    session_start(&session, &launch);
    CHECK(session_ended(&session));
    CHECK_NUMBER(session.status, 1);
    CHECK_TEXT(session.errors, message);
    CHECK_NUMBER(session.screen.bytes, 0);
    session_check_modes(&session);
    session_finish(&session);

    /* The window grows while the program runs. */
    check_case("%s", "larger window");
    launch.columns = 80;
    launch.rows = 24;
    session_start(&session, &launch);
    CHECK(session_pictures(&session, 5));
    session_window(&session, 1900, 1900);
    CHECK(session_ended(&session));
    CHECK_NUMBER(session.status, 1);
    CHECK_TEXT(session.errors, message);
    session_check_restored(&session);
    session_finish(&session);
}

#ifdef __linux__
/* Memory in use, in kilobytes. */
static long memory_of(pid_t process)
{
    char name[60];
    long pages = -1;

    (void)snprintf(name, sizeof name, "/proc/%ld/statm", (long)process);
    FILE *file = fopen(name, "r");
    if (file != NULL) {
        if (fscanf(file, "%*d %ld", &pages) != 1)
            pages = -1;
        (void)fclose(file);
    }
    return pages * (sysconf(_SC_PAGESIZE) / 1024);
}
#endif

void test_memory_growth(void)
{
#ifdef __linux__
    struct session session;

    start(&session, "--delay 1 --pipes 20 --fill 100", 100, 40);
    CHECK(session_pictures(&session, 300));
    long early = memory_of(session.program);
    CHECK(session_pictures(&session, 2000));
    long late = memory_of(session.program);
    check_case("%ld kB after 300 pictures, %ld kB after 2300", early, late);
    /* Sanitizers keep freed memory for a while and need some of their own. */
    CHECK(early > 0 && late <= early + (SANITIZED ? 5000 : 300));
    session_keys(&session, "q");
    expect_end(&session, 0);
#endif
}
