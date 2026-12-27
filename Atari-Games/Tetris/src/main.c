#include "options.h"
#include "play.h"
#include "results.h"
#include "terminal.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

enum { STATUS_GOOD = 0, STATUS_NOT_STORED = 1, STATUS_WRONG_USE = 2 };

static uint64_t accidental_seed(void)
{
    uint64_t seed = 0;
    const int descriptor = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    ssize_t count = -1;
    if (descriptor >= 0) {
        count = read(descriptor, &seed, sizeof seed);
        close(descriptor);
    }
    if (count != (ssize_t)sizeof seed)
        seed = (uint64_t)time(NULL) * 1000003u ^ (uint64_t)clock_now() ^ (uint64_t)getpid() << 32;
    return seed;
}

static void complain(const char *message)
{
    fprintf(stderr, "tetris: %s\n", message);
}

static void report_damage(const Damage *damage, const char *path)
{
    if (damage->damaged_lines == 1)
        fprintf(stderr, "tetris: line %d of %s is damaged and was skipped\n", damage->first_damaged, path);
    else if (damage->damaged_lines > 1)
        fprintf(stderr, "tetris: %d lines of %s are damaged and were skipped, the first one is line %d\n",
                damage->damaged_lines, path, damage->first_damaged);
}

static int finish_output(int status)
{
    if (fflush(stdout) != 0 || ferror(stdout)) {
        complain("cannot write to standard output");
        return STATUS_NOT_STORED;
    }
    return status;
}

static int show_scores(const char *path)
{
    Results results;
    Damage damage;
    char message[MESSAGE_BYTES];
    if (!results_read(path, &results, &damage, message)) {
        complain(message);
        return STATUS_NOT_STORED;
    }
    report_damage(&damage, path);
    results_print(stdout, &results, -1);
    return finish_output(STATUS_GOOD);
}

static int import_scores(const char *path, const char *from)
{
    Results more, results;
    Damage damage;
    char message[MESSAGE_BYTES];
    int place;
    if (access(from, F_OK) != 0) {
        snprintf(message, sizeof message, "cannot read %s: %s", from, strerror(errno));
        complain(message);
        return STATUS_NOT_STORED;
    }
    if (!results_read(from, &more, &damage, message)) {
        complain(message);
        return STATUS_NOT_STORED;
    }
    report_damage(&damage, from);
    if (!results_add(path, &more, &results, &place, &damage, message)) {
        complain(message);
        return STATUS_NOT_STORED;
    }
    report_damage(&damage, path);
    results_print(stdout, &results, -1);
    return finish_output(STATUS_GOOD);
}

static int play(const Options *options, const char *path, uint64_t seed)
{
    static const char *const reasons[] = {
        [ENDED_BY_RULES] = "Game over: there was no room for the next piece.",
        [ENDED_BY_PLAYER] = "Game ended.",
        [ENDED_BY_SIGNAL] = "Game ended by a signal.",
        [TERMINAL_GONE] = "Game ended: the terminal has gone.",
    };
    Results results;
    Damage damage;
    char message[MESSAGE_BYTES];
    int status = STATUS_GOOD;

    /* A list that cannot be read is reported at the end, where the text stays visible. */
    long long best = 0;
    if (path != NULL && results_read(path, &results, &damage, message) && results.own.count > 0)
        best = results.own.entries[0].points;

    Game game;
    Ending ending;
    if (!play_in_terminal(options, seed, best, &game, &ending)) {
        fprintf(stderr, "tetris: the terminal cannot be used: %s\n", strerror(errno));
        return STATUS_WRONG_USE;
    }

    int place = -1;
    bool stored = false;
    if (path != NULL && game.points > 0) {
        Results mine;
        memset(&mine, 0, sizeof mine);
        mine.own.count = 1;
        mine.own.entries[0].points = game.points;
        mine.own.entries[0].second = game.rows;
        mine.own.entries[0].level = game_level(&game);
        date_now(mine.own.entries[0].date);
        strcpy(mine.own.entries[0].name, options->name);
        stored = results_add(path, &mine, &results, &place, &damage, message);
        if (!stored)
            status = STATUS_NOT_STORED;
    }

    printf("%s\n", reasons[ending]);
    printf("%s: %lld points, %ld rows, level %d.", options->name, game.points, game.rows, game_level(&game));
    if (path != NULL && game.points > 0) {
        if (place >= 0)
            printf(" Rank %d of the best %d.", place + 1, (int)LIST_LENGTH);
        else
            printf(" Not among the best %d.", (int)LIST_LENGTH);
        printf("\n\n");
        results_print(stdout, &results, place);
    } else {
        printf("\n");
    }
    fflush(stdout);
    if (path != NULL && game.points > 0) {
        report_damage(&damage, path);
        if (!stored)
            fprintf(stderr, "tetris: the result was not stored: %s\n", message);
    }
    return status;
}

int main(int count, char **arguments)
{
    signal(SIGXFSZ, SIG_IGN); /* a limit for the size of files is an error of writing, not the end of the program */
    Options options;
    if (!options_read(&options, count, arguments))
        return STATUS_WRONG_USE;
    if (options.help) {
        options_print_help();
        return finish_output(STATUS_GOOD);
    }
    if (options.version) {
        printf("tetris %s\n", TETRIS_VERSION);
        return finish_output(STATUS_GOOD);
    }
    const uint64_t seed = options.seed_given ? options.seed : accidental_seed();
    if (options.simulate != NULL)
        return play_text(&options, seed, stdout) ? finish_output(STATUS_GOOD) : STATUS_WRONG_USE;

    char usual[PATH_MAX];
    const char *path = options.scores;
    if (path == NULL && !options.no_scores) {
        if (results_usual_path(usual, sizeof usual)) {
            path = usual;
        } else {
            complain("there is no home directory for the list of results; use --scores FILE or --no-scores");
            return STATUS_NOT_STORED;
        }
    }
    if (options.import != NULL)
        return import_scores(path, options.import);
    if (options.show_scores)
        return show_scores(path);
    if (!terminal_available()) {
        complain("the game needs a terminal for input and output; see also --simulate and --show-scores");
        return STATUS_WRONG_USE;
    }
    return play(&options, path, seed);
}
