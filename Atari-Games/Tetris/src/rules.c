#include "rules.h"

#include <string.h>

/* Every piece as it appears: the size of its box and its cells inside this box. */
static const struct {
    int box;
    Cell cells[PIECE_CELLS];
} shapes[] = {
    [NO_PIECE] = {1, {{0, 0}, {0, 0}, {0, 0}, {0, 0}}},
    [PIECE_I] = {4, {{0, 2}, {1, 2}, {2, 2}, {3, 2}}},
    [PIECE_O] = {2, {{0, 0}, {1, 0}, {0, 1}, {1, 1}}},
    [PIECE_T] = {3, {{0, 1}, {1, 1}, {2, 1}, {1, 2}}},
    [PIECE_S] = {3, {{0, 1}, {1, 1}, {1, 2}, {2, 2}}},
    [PIECE_Z] = {3, {{0, 2}, {1, 2}, {1, 1}, {2, 1}}},
    [PIECE_J] = {3, {{0, 2}, {0, 1}, {1, 1}, {2, 1}}},
    [PIECE_L] = {3, {{0, 1}, {1, 1}, {2, 1}, {2, 2}}},
};

void placement_cells(Placement placement, Cell cells[PIECE_CELLS])
{
    const int box = shapes[placement.piece].box;
    for (int i = 0; i < PIECE_CELLS; i++) {
        Cell cell = shapes[placement.piece].cells[i];
        for (int turn = 0; turn < placement.turn; turn++) {
            const Cell turned = {cell.row, box - 1 - cell.column};
            cell = turned;
        }
        cells[i].column = placement.column + cell.column;
        cells[i].row = placement.row + cell.row;
    }
}

bool game_fits(const Game *game, Placement placement)
{
    Cell cells[PIECE_CELLS];
    placement_cells(placement, cells);
    for (int i = 0; i < PIECE_CELLS; i++) {
        const Cell cell = cells[i];
        if (cell.column < 0 || cell.column >= COLUMNS || cell.row < 0 || cell.row >= ROWS)
            return false;
        if (game->board[cell.row][cell.column] != NO_PIECE)
            return false;
    }
    return true;
}

static Placement moved(Placement placement, int columns, int rows)
{
    placement.column += columns;
    placement.row += rows;
    return placement;
}

static bool rests(const Game *game)
{
    return !game_fits(game, moved(game->current, 0, -1));
}

Placement game_landing(const Game *game)
{
    Placement landing = game->current;
    while (game_fits(game, moved(landing, 0, -1)))
        landing.row--;
    return landing;
}

int game_level(const Game *game)
{
    return game->first_level + (int)(game->rows / 10);
}

/* 30 ms plus a part that starts at 770 ms and loses 18.7 % with every level. */
int64_t fall_time(int level)
{
    int64_t shrinking = INT64_C(770000000); /* nanoseconds, so that high levels still differ */
    for (int i = 1; i < level && shrinking > 0; i++)
        shrinking = shrinking * 813 / 1000;
    return 30000 + shrinking / 1000;
}

/* SplitMix64: one addition and three mixing steps per number, the same on every computer. */
static uint64_t random_number(uint64_t *state)
{
    uint64_t mixed = (*state += UINT64_C(0x9E3779B97F4A7C15));
    mixed = (mixed ^ (mixed >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    mixed = (mixed ^ (mixed >> 27)) * UINT64_C(0x94D049BB133111EB);
    return mixed ^ (mixed >> 31);
}

/* 0 to limit-1, all equally likely: numbers above the last full multiple of the limit are thrown away. */
static int random_below(uint64_t *state, int limit)
{
    const uint64_t range = (uint64_t)limit;
    const uint64_t usable = UINT64_MAX - UINT64_MAX % range;
    uint64_t number;
    do {
        number = random_number(state);
    } while (number >= usable);
    return (int)(number % range);
}

static Piece draw_from_group(Game *game)
{
    if (game->group_left == 0) {
        for (int i = 0; i < 7; i++)
            game->group[i] = (Piece)(PIECE_I + i);
        game->group_left = 7;
    }
    const int chosen = random_below(&game->random_state, game->group_left);
    const Piece piece = game->group[chosen];
    game->group[chosen] = game->group[--game->group_left];
    return piece;
}

/* Starts the time on the ground if the piece has just come to rest. */
static void notice_ground(Game *game)
{
    if (!game->touched && rests(game)) {
        game->touched = true;
        game->until_settled = GROUND_TIME;
    }
}

/* Puts a piece into the middle, its lower half in the highest visible row. */
static void enter(Game *game, Piece piece)
{
    const int box = shapes[piece].box;
    int lowest = box;
    for (int i = 0; i < PIECE_CELLS; i++)
        if (shapes[piece].cells[i].row < lowest)
            lowest = shapes[piece].cells[i].row;

    game->current.piece = piece;
    game->current.turn = 0;
    game->current.column = (COLUMNS - box) / 2;
    game->current.row = VISIBLE_ROWS - 1 - lowest;
    game->lowest_row = game->current.row;
    game->touched = false;
    game->delays = 0;
    game->until_fall = fall_time(game_level(game));
    game->phase = game_fits(game, game->current) ? FALLING : OVER;
    if (game->phase == FALLING)
        notice_ground(game);
}

static void enter_next(Game *game)
{
    const Piece piece = game->next[0];
    for (int i = 1; i < PREVIEW; i++)
        game->next[i - 1] = game->next[i];
    game->next[PREVIEW - 1] = draw_from_group(game);
    enter(game, piece);
}

void game_start(Game *game, uint64_t seed, int first_level)
{
    memset(game, 0, sizeof *game);
    game->first_level = first_level;
    game->random_state = seed;
    for (int i = 0; i < PREVIEW; i++)
        game->next[i] = draw_from_group(game);
    enter_next(game);
}

static void remove_full_rows(Game *game)
{
    int target = 0;
    for (int row = 0; row < ROWS; row++) {
        if (game->full_rows & (UINT32_C(1) << row))
            continue;
        if (target != row)
            memcpy(game->board[target], game->board[row], sizeof game->board[row]);
        target++;
    }
    for (; target < ROWS; target++)
        memset(game->board[target], NO_PIECE, sizeof game->board[target]);
    game->full_rows = 0;
    enter_next(game);
}

static void settle(Game *game)
{
    static const int row_points[] = {0, 100, 300, 500, 800};
    Cell cells[PIECE_CELLS];
    placement_cells(game->current, cells);
    for (int i = 0; i < PIECE_CELLS; i++)
        game->board[cells[i].row][cells[i].column] = (unsigned char)game->current.piece;

    int full = 0;
    for (int row = 0; row < ROWS; row++) {
        int filled = 0;
        while (filled < COLUMNS && game->board[row][filled] != NO_PIECE)
            filled++;
        if (filled == COLUMNS) {
            game->full_rows |= UINT32_C(1) << row;
            full++;
        }
    }
    game->hold_used = false;
    if (full == 0) {
        enter_next(game);
        return;
    }
    game->points += (long long)row_points[full] * game_level(game);
    game->rows += full;
    game->phase = CLEARING;
    game->until_cleared = CLEARING_TIME;
}

static void fall(Game *game)
{
    game->current.row--;
    game->until_fall = fall_time(game_level(game));
    if (game->current.row < game->lowest_row) {
        game->lowest_row = game->current.row;
        game->touched = false;
    }
    notice_ground(game);
}

/* After a successful move: a piece that has touched the ground gets its full time back, but only so often. */
static void restart_ground_time(Game *game)
{
    if (game->touched && game->delays < MAX_DELAYS) {
        game->delays++;
        game->until_settled = GROUND_TIME;
    }
    notice_ground(game);
}

static bool shift(Game *game, int columns)
{
    const Placement target = moved(game->current, columns, 0);
    if (!game_fits(game, target))
        return false;
    game->current = target;
    restart_ground_time(game);
    return true;
}

static bool turn(Game *game, int quarters)
{
    /* In place, then one column to either side, for the I piece also two, and at last one row up. */
    static const Cell attempts[] = {{0, 0}, {-1, 0}, {1, 0}, {-2, 0}, {2, 0}, {0, 1}};
    Placement turned = game->current;
    turned.turn = (turned.turn + quarters) % 4;
    for (size_t i = 0; i < sizeof attempts / sizeof attempts[0]; i++) {
        const bool two_columns = attempts[i].column == -2 || attempts[i].column == 2;
        if (two_columns && turned.piece != PIECE_I)
            continue;
        const Placement target = moved(turned, attempts[i].column, attempts[i].row);
        if (game_fits(game, target)) {
            game->current = target;
            restart_ground_time(game);
            return true;
        }
    }
    return false;
}

static bool drop(Game *game)
{
    const int rows = game->current.row - game_landing(game).row;
    if (rows == 0) {
        settle(game);
        return true;
    }
    game->points += 2 * rows;
    for (int i = 0; i < rows; i++)
        fall(game);
    return true;
}

static bool hold(Game *game)
{
    if (game->hold_used)
        return false;
    const Piece returning = game->held;
    game->held = game->current.piece;
    if (returning == NO_PIECE)
        enter_next(game);
    else
        enter(game, returning);
    game->hold_used = true;
    return true;
}

bool game_act(Game *game, Action action)
{
    if (game->phase == CLEARING)
        remove_full_rows(game);
    if (game->phase == OVER)
        return false;
    switch (action) {
    case MOVE_LEFT:
        return shift(game, -1);
    case MOVE_RIGHT:
        return shift(game, 1);
    case TURN_CLOCKWISE:
        return turn(game, 1);
    case TURN_COUNTER_CLOCKWISE:
        return turn(game, 3);
    case SOFT_DROP:
        if (rests(game))
            return false;
        fall(game);
        game->points++;
        return true;
    case HARD_DROP:
        return drop(game);
    case HOLD:
        return hold(game);
    }
    return false;
}

int64_t game_next_event(const Game *game)
{
    if (game->phase == OVER)
        return -1;
    if (game->phase == CLEARING)
        return game->until_cleared;
    return rests(game) ? game->until_settled : game->until_fall;
}

static void pass(int64_t *timer, int64_t microseconds)
{
    *timer = *timer > microseconds ? *timer - microseconds : 0;
}

void game_advance(Game *game, int64_t microseconds)
{
    while (microseconds > 0 && game->phase != OVER) {
        const int64_t event = game_next_event(game);
        const int64_t passed = event < microseconds ? event : microseconds;
        microseconds -= passed;
        if (game->phase == CLEARING) {
            pass(&game->until_cleared, passed);
            if (game->until_cleared == 0)
                remove_full_rows(game);
            continue;
        }
        const bool resting = rests(game);
        if (game->touched)
            pass(&game->until_settled, passed);
        if (!resting)
            pass(&game->until_fall, passed);
        if (resting && game->until_settled == 0)
            settle(game);
        else if (!resting && game->until_fall == 0)
            fall(game);
    }
}

void game_step(Game *game)
{
    const int64_t event = game_next_event(game);
    if (event >= 0)
        game_advance(game, event > 0 ? event : 1);
}
