/* The rules of the game. Nothing in here knows about terminals, files or the clock of the computer:
 * time is handed in as a number of microseconds, chance comes from a seed. */
#ifndef TETRIS_RULES_H
#define TETRIS_RULES_H

#include <stdbool.h>
#include <stdint.h>

enum {
    COLUMNS = 10,
    VISIBLE_ROWS = 20,
    ROWS = 24, /* four hidden rows above the visible ones */
    PREVIEW = 3,
    PIECE_CELLS = 4,
    FIRST_LEVEL_MAX = 20,
    MAX_DELAYS = 15 /* how often a move may restart the time on the ground */
};

#define GROUND_TIME INT64_C(500000)  /* microseconds a piece can still be moved on the ground */
#define CLEARING_TIME INT64_C(200000) /* microseconds completed rows stay visible */

typedef enum { NO_PIECE, PIECE_I, PIECE_O, PIECE_T, PIECE_S, PIECE_Z, PIECE_J, PIECE_L } Piece;

/* Row 0 is the floor, column 0 the left edge. */
typedef struct {
    int column, row;
} Cell;

/* A piece in its box: `column` and `row` give the lower left corner of the box, `turn` counts quarter
 * turns clockwise. */
typedef struct {
    Piece piece;
    int turn;
    int column, row;
} Placement;

typedef enum { FALLING, CLEARING, OVER } Phase;

typedef enum {
    MOVE_LEFT,
    MOVE_RIGHT,
    TURN_COUNTER_CLOCKWISE,
    TURN_CLOCKWISE,
    SOFT_DROP,
    HARD_DROP,
    HOLD
} Action;

typedef struct {
    unsigned char board[ROWS][COLUMNS]; /* a Piece per cell */
    Phase phase;
    Placement current;
    Piece next[PREVIEW];
    Piece held;
    bool hold_used;

    long long points;
    long rows;
    int first_level;

    /* What follows is bookkeeping of the rules. */
    int lowest_row;         /* the deepest row that the current piece has reached */
    bool touched;           /* it has rested on something in that row */
    int delays;             /* how often the time on the ground was restarted */
    int64_t until_fall;     /* microseconds */
    int64_t until_settled;  /* microseconds, counts while `touched` */
    int64_t until_cleared;  /* microseconds, counts in phase CLEARING */
    uint32_t full_rows;     /* one bit per completed row in phase CLEARING */
    Piece group[7];         /* the rest of the current group of seven */
    int group_left;
    uint64_t random_state;
} Game;

void game_start(Game *game, uint64_t seed, int first_level);

/* Carries out what the player wants. Returns false if it was not possible.
 * If completed rows are still shown, they are removed first, so that no key is lost. Apart from that nothing has
 * changed when the result is false. */
bool game_act(Game *game, Action action);

/* Lets time pass. */
void game_advance(Game *game, int64_t microseconds);

/* Microseconds until something happens by itself, or -1 if the game is over. */
int64_t game_next_event(const Game *game);

/* Lets exactly as much time pass as the next event needs. */
void game_step(Game *game);

int game_level(const Game *game);
int64_t fall_time(int level);

bool game_fits(const Game *game, Placement placement);
/* Where the current piece would come to rest. */
Placement game_landing(const Game *game);
void placement_cells(Placement placement, Cell cells[PIECE_CELLS]);

#endif
