#include "play.h"

#include "picture.h"
#include "screen.h"
#include "terminal.h"

#include <string.h>

/* If the computer was asleep or very busy, the game does not make up for more than this (microseconds). */
enum { LONGEST_DELAY = 250000 };

typedef struct {
    Game *game;
    Mode mode;
    bool cramped; /* the terminal is too small to play */
    bool end;
} Session;

static bool runs(const Session *session)
{
    return session->mode == MODE_PLAY && !session->cramped;
}

static void press(Session *session, Key key)
{
    static const struct {
        Key key;
        Action action;
    } actions[] = {
        {KEY_LEFT, MOVE_LEFT},
        {KEY_RIGHT, MOVE_RIGHT},
        {KEY_TURN_LEFT, TURN_COUNTER_CLOCKWISE},
        {KEY_TURN_RIGHT, TURN_CLOCKWISE},
        {KEY_DOWN, SOFT_DROP},
        {KEY_DROP, HARD_DROP},
        {KEY_HOLD, HOLD},
    };
    if (key == KEY_END) {
        session->end = true;
    } else if (key == KEY_PAUSE) {
        session->mode = session->mode == MODE_PLAY ? MODE_PAUSE : MODE_PLAY;
    } else if (key == KEY_HELP) {
        session->mode = session->mode == MODE_HELP ? MODE_PLAY : MODE_HELP;
    } else if (runs(session)) {
        for (size_t i = 0; i < sizeof actions / sizeof actions[0]; i++)
            if (actions[i].key == key)
                game_act(session->game, actions[i].action);
    }
}

bool play_in_terminal(const Options *options, uint64_t seed, long long best, Game *game, Ending *ending)
{
    static Screen screen;
    static Picture picture;
    static char text[SCREEN_TEXT];
    Session session = {game, MODE_PLAY, false, false};
    KeyReader reader = {AT_START};
    int columns, rows;

    if (!terminal_open() || !terminal_enter())
        return false;
    screen.colours = !options->letters;
    screen_forget(&screen);
    terminal_size(&columns, &rows);
    game_start(game, seed, options->level);

    *ending = ENDED_BY_PLAYER;
    int64_t last = clock_now();
    int64_t escape_ends = 0;
    for (;;) {
        if (!picture_possible(columns, rows)) {
            session.cramped = true;
        } else if (session.cramped) {
            session.cramped = false;
            if (session.mode == MODE_PLAY)
                session.mode = MODE_PAUSE;
        }
        const View view = {game, &options->keys, session.mode, options->letters, best};
        picture_draw(&picture, &view, columns, rows);
        terminal_write(text, screen_update(&screen, &picture, columns, rows, text));

        int64_t patience = runs(&session) ? game_next_event(game) : -1;
        if (keyreader_waiting(&reader)) {
            const int64_t rest = escape_ends > last ? escape_ends - last : 0;
            patience = patience < 0 || rest < patience ? rest : patience;
        }
        const TerminalEvents events = terminal_wait(patience);

        const int64_t now = clock_now();
        if (runs(&session)) {
            const int64_t passed = now - last;
            game_advance(game, passed < patience + LONGEST_DELAY ? passed : patience + LONGEST_DELAY);
        }
        last = now;

        if (events.end) {
            *ending = ENDED_BY_SIGNAL;
            break;
        }
        if (events.input) {
            unsigned char bytes[256];
            size_t count;
            if (!terminal_read(bytes, sizeof bytes, &count)) {
                *ending = TERMINAL_GONE;
                break;
            }
            for (size_t i = 0; i < count && !session.end && game->phase != OVER; i++)
                press(&session, keyreader_feed(&reader, &options->keys, bytes[i]));
            escape_ends = now + ESCAPE_TIME;
        } else if (keyreader_waiting(&reader) && now >= escape_ends) {
            keyreader_give_up(&reader);
        }
        if (session.end)
            break;
        if (game->phase == OVER) {
            *ending = ENDED_BY_RULES;
            break;
        }
        if (events.stop) {
            terminal_leave();
            terminal_stop();
        }
        if (events.stop || events.resumed) {
            /* Somebody else has used the terminal in the meantime. */
            if (!terminal_enter()) {
                *ending = TERMINAL_GONE;
                break;
            }
            screen_forget(&screen);
            if (session.mode == MODE_PLAY)
                session.mode = MODE_PAUSE;
            terminal_size(&columns, &rows);
            last = clock_now();
        }
        if (events.resized) {
            terminal_size(&columns, &rows);
            screen_forget(&screen);
        }
    }
    terminal_leave();
    return true;
}

static void print_board(const Game *game, FILE *output)
{
    char rows[ROWS][COLUMNS + 1];
    for (int row = 0; row < ROWS; row++) {
        for (int column = 0; column < COLUMNS; column++)
            rows[row][column] = piece_letter((Piece)game->board[row][column]);
        rows[row][COLUMNS] = '\0';
    }
    if (game->phase == FALLING) {
        Cell cells[PIECE_CELLS];
        placement_cells(game_landing(game), cells);
        for (int i = 0; i < PIECE_CELLS; i++)
            rows[cells[i].row][cells[i].column] = ':';
        placement_cells(game->current, cells);
        for (int i = 0; i < PIECE_CELLS; i++)
            rows[cells[i].row][cells[i].column] = piece_letter(game->current.piece);
    }
    for (int row = ROWS - 1; row >= 0; row--)
        if (row < VISIBLE_ROWS || strcmp(rows[row], "..........") != 0)
            fprintf(output, "%c%s%c\n", row < VISIBLE_ROWS ? '|' : ' ', rows[row], row < VISIBLE_ROWS ? '|' : ' ');
    fprintf(output, "+----------+\n");
}

bool play_text(const Options *options, uint64_t seed, FILE *output)
{
    Game game;
    Session session = {&game, MODE_PLAY, false, false};
    KeyReader reader = {AT_START};
    game_start(&game, seed, options->level);

    for (const char *at = options->simulate; *at != '\0' && !session.end && game.phase != OVER; at++) {
        if (*at == '.' && !keyreader_waiting(&reader)) {
            if (runs(&session))
                game_step(&game);
            continue;
        }
        const Key key = keyreader_feed(&reader, &options->keys, (unsigned char)*at);
        if (key == KEY_UNKNOWN) {
            fprintf(stderr, "tetris: character %d of the keys has no meaning\n", (int)(at - options->simulate) + 1);
            return false;
        }
        press(&session, key);
    }
    if (game.phase == CLEARING)
        game_step(&game);

    print_board(&game, output);
    const char *state = game.phase == OVER ? "over" : session.end ? "ended" : session.mode != MODE_PLAY ? "paused" : "running";
    fprintf(output, "points %lld  rows %ld  level %d  game %s\n", game.points, game.rows, game_level(&game), state);
    fprintf(output, "hold %c  next", game.held == NO_PIECE ? '-' : piece_letter(game.held));
    for (int i = 0; i < PREVIEW; i++)
        fprintf(output, " %c", piece_letter(game.next[i]));
    fprintf(output, "  seed %llu\n", (unsigned long long)seed);
    return true;
}
