#include "check.h"
#include "rules.h"

#include <string.h>

static const Piece all_pieces[] = {PIECE_I, PIECE_O, PIECE_T, PIECE_S, PIECE_Z, PIECE_J, PIECE_L};

/* A running game with an empty board and this piece on its way down. */
static Game game_with(Piece piece, int turn, int column, int row)
{
    Game game;
    game_start(&game, 1, 1);
    game.current = (Placement){piece, turn, column, row};
    game.lowest_row = row;
    game.touched = false;
    game.delays = 0;
    game.until_fall = fall_time(1);
    return game;
}

/* Fills a row except for some columns. */
static void fill_row(Game *game, int row, int first_free, int count)
{
    for (int column = 0; column < COLUMNS; column++)
        game->board[row][column] = column >= first_free && column < first_free + count ? NO_PIECE : PIECE_J;
}

static void edges(const Placement placement, int *left, int *right, int *bottom)
{
    Cell cells[PIECE_CELLS];
    placement_cells(placement, cells);
    *left = *right = cells[0].column;
    *bottom = cells[0].row;
    for (int i = 1; i < PIECE_CELLS; i++) {
        *left = cells[i].column < *left ? cells[i].column : *left;
        *right = cells[i].column > *right ? cells[i].column : *right;
        *bottom = cells[i].row < *bottom ? cells[i].row : *bottom;
    }
}

static bool same_cells(Placement a, Placement b)
{
    Cell of_a[PIECE_CELLS], of_b[PIECE_CELLS];
    placement_cells(a, of_a);
    placement_cells(b, of_b);
    int matches = 0;
    for (int i = 0; i < PIECE_CELLS; i++)
        for (int j = 0; j < PIECE_CELLS; j++)
            matches += of_a[i].column == of_b[j].column && of_a[i].row == of_b[j].row;
    return matches == PIECE_CELLS;
}

static void test_shapes(void)
{
    check_case("shapes");
    for (int i = 0; i < 7; i++) {
        const Piece piece = all_pieces[i];
        for (int turn = 0; turn < 4; turn++) {
            Cell cells[PIECE_CELLS];
            placement_cells((Placement){piece, turn, 3, 10}, cells);
            int touching = 0;
            for (int a = 0; a < PIECE_CELLS; a++)
                for (int b = 0; b < PIECE_CELLS; b++) {
                    const int distance = (cells[a].column - cells[b].column) * (cells[a].column - cells[b].column)
                                         + (cells[a].row - cells[b].row) * (cells[a].row - cells[b].row);
                    CHECK((a == b) == (distance == 0));
                    touching += distance == 1;
                }
            CHECK_NUMBER(touching, piece == PIECE_O ? 8 : 6); /* each contact is seen from both sides */
        }
    }
    /* All seven differ, whatever their turn. */
    for (int i = 0; i < 7; i++)
        for (int j = i + 1; j < 7; j++)
            for (int turn = 0; turn < 4; turn++)
                for (int column = -3; column <= 3; column++)
                    for (int row = -3; row <= 3; row++)
                        CHECK(!same_cells((Placement){all_pieces[i], 0, 0, 0},
                                          (Placement){all_pieces[j], turn, column, row}));
}

static void test_turning(void)
{
    check_case("turning in the open");
    for (int i = 0; i < 7; i++) {
        Game game = game_with(all_pieces[i], 0, 3, 10);
        const Placement start = game.current;
        for (int turn = 1; turn <= 4; turn++) {
            CHECK(game_act(&game, TURN_CLOCKWISE));
            CHECK_NUMBER(game.current.turn, turn % 4);
            CHECK_NUMBER(game.current.column, 3);
            CHECK_NUMBER(game.current.row, 10);
        }
        CHECK(same_cells(game.current, start));
        CHECK(game_act(&game, TURN_COUNTER_CLOCKWISE));
        CHECK_NUMBER(game.current.turn, 3);
        CHECK(game_act(&game, TURN_CLOCKWISE));
        CHECK(same_cells(game.current, start));
    }
    /* Clockwise is clockwise: the nose of the T goes from up to right. */
    Game game = game_with(PIECE_T, 0, 3, 10);
    game_act(&game, TURN_CLOCKWISE);
    Cell cells[PIECE_CELLS];
    placement_cells(game.current, cells);
    int right = 0;
    for (int i = 0; i < PIECE_CELLS; i++)
        right += cells[i].column == 5;
    CHECK_NUMBER(right, 1);
}

static void test_walls_and_floor(void)
{
    check_case("walls and floor");
    for (int i = 0; i < 7; i++) {
        for (int turn = 0; turn < 4; turn++) {
            int left, right, bottom;
            Game game = game_with(all_pieces[i], turn, 3, 10);
            while (game_act(&game, MOVE_LEFT)) {
            }
            edges(game.current, &left, &right, &bottom);
            CHECK_NUMBER(left, 0);
            while (game_act(&game, MOVE_RIGHT)) {
            }
            edges(game.current, &left, &right, &bottom);
            CHECK_NUMBER(right, COLUMNS - 1);
            while (game_act(&game, SOFT_DROP)) {
            }
            edges(game.current, &left, &right, &bottom);
            CHECK_NUMBER(bottom, 0);
            CHECK(!game_act(&game, SOFT_DROP));
        }
    }
}

static void test_pushing_away(void)
{
    int left, right, bottom;

    check_case("turn at the left wall");
    Game game = game_with(PIECE_T, 1, 3, 10); /* upright, the column left of it is free */
    while (game_act(&game, MOVE_LEFT)) {
    }
    int column = game.current.column;
    CHECK(game_act(&game, TURN_CLOCKWISE));
    CHECK_NUMBER(game.current.column, column + 1);
    edges(game.current, &left, &right, &bottom);
    CHECK_NUMBER(left, 0);

    check_case("turn at the right wall");
    game = game_with(PIECE_T, 3, 3, 10);
    while (game_act(&game, MOVE_RIGHT)) {
    }
    column = game.current.column;
    CHECK(game_act(&game, TURN_CLOCKWISE));
    CHECK_NUMBER(game.current.column, column - 1);
    edges(game.current, &left, &right, &bottom);
    CHECK_NUMBER(right, COLUMNS - 1);

    check_case("the I piece is pushed by two columns");
    game = game_with(PIECE_I, 1, 3, 10);
    while (game_act(&game, MOVE_LEFT)) {
    }
    column = game.current.column;
    CHECK_NUMBER(column, -2);
    CHECK(game_act(&game, TURN_CLOCKWISE));
    CHECK_NUMBER(game.current.column, 0);
    game = game_with(PIECE_I, 3, 3, 10);
    while (game_act(&game, MOVE_RIGHT)) {
    }
    CHECK_NUMBER(game.current.column, 8);
    CHECK(game_act(&game, TURN_CLOCKWISE));
    CHECK_NUMBER(game.current.column, 6);

    check_case("other pieces are not pushed by two columns");
    game = game_with(PIECE_T, 1, 3, 10);
    /* Only the place two columns to the right is free. */
    game.board[11][3] = game.board[10][5] = game.board[12][5] = PIECE_J;
    CHECK(game_fits(&game, (Placement){PIECE_T, 2, 5, 10}));
    CHECK(!game_act(&game, TURN_CLOCKWISE));

    check_case("turn on the floor goes one row up");
    game = game_with(PIECE_T, 0, 3, -1); /* flat on the floor */
    CHECK(!game_act(&game, SOFT_DROP));
    CHECK(game_act(&game, TURN_CLOCKWISE));
    CHECK_NUMBER(game.current.row, 0);
    CHECK_NUMBER(game.current.column, 3);
    edges(game.current, &left, &right, &bottom);
    CHECK_NUMBER(bottom, 0);

    check_case("a turn without room is refused");
    game = game_with(PIECE_I, 1, 2, 0); /* upright in a shaft of one column */
    for (int row = 0; row < 8; row++)
        fill_row(&game, row, 4, 1);
    const Game before = game;
    CHECK(!game_act(&game, TURN_CLOCKWISE));
    CHECK(!game_act(&game, TURN_COUNTER_CLOCKWISE));
    CHECK(!game_act(&game, MOVE_LEFT));
    CHECK(!game_act(&game, MOVE_RIGHT));
    CHECK(memcmp(&before, &game, sizeof game) == 0);

    check_case("the order of the attempts");
    game = game_with(PIECE_T, 1, 3, 10);
    game.board[11][3] = PIECE_J; /* in the way of the left arm; left would need column 2 and 3, right is free */
    CHECK(game_act(&game, TURN_CLOCKWISE));
    CHECK_NUMBER(game.current.column, 4);
    game = game_with(PIECE_T, 0, 3, 10);
    game.board[10][4] = PIECE_J; /* in the way of the lower end; left and right are free */
    CHECK(game_fits(&game, (Placement){PIECE_T, 1, 4, 10}));
    CHECK(game_act(&game, TURN_CLOCKWISE));
    CHECK_NUMBER(game.current.column, 2);
}

static int settled_cells(const Game *game)
{
    int count = 0;
    for (int row = 0; row < ROWS; row++)
        for (int column = 0; column < COLUMNS; column++)
            count += game->board[row][column] != NO_PIECE;
    return count;
}

/* Moves a piece on the ground as often as this gives time, and returns how often. */
static int moves_on_the_ground(Game *game)
{
    int moves = 0;
    while (settled_cells(game) == 0 && moves < 100) {
        CHECK(game_act(game, moves % 2 ? MOVE_LEFT : MOVE_RIGHT));
        moves++;
        game_advance(game, GROUND_TIME - 1);
    }
    return moves;
}

static void test_ground_time(void)
{
    check_case("half a second on the ground");
    Game game = game_with(PIECE_O, 0, 4, 1);
    game_advance(&game, fall_time(1));
    CHECK_NUMBER(game.current.row, 0);
    game_advance(&game, GROUND_TIME - 1);
    CHECK_NUMBER(settled_cells(&game), 0);
    CHECK(game_act(&game, MOVE_LEFT)); /* starts the time again */
    game_advance(&game, GROUND_TIME - 1);
    CHECK_NUMBER(settled_cells(&game), 0);
    game_advance(&game, 1);
    CHECK_NUMBER(settled_cells(&game), 4);
    CHECK_NUMBER(game.board[0][3], PIECE_O);
    CHECK_NUMBER(game.board[1][4], PIECE_O);

    check_case("a refused move gives no time");
    game = game_with(PIECE_O, 0, 0, 0);
    game_advance(&game, 1); /* notices the ground */
    game_act(&game, HARD_DROP);
    game = game_with(PIECE_O, 0, 0, 1);
    game_advance(&game, fall_time(1));
    game_advance(&game, GROUND_TIME - 1);
    CHECK(!game_act(&game, MOVE_LEFT));
    game_advance(&game, 1);
    CHECK_NUMBER(settled_cells(&game), 4);

    check_case("at most 15 delays");
    game = game_with(PIECE_O, 0, 4, 1);
    game_advance(&game, fall_time(1));
    CHECK_NUMBER(moves_on_the_ground(&game), MAX_DELAYS + 1); /* the last move is made, but no longer gives time */

    check_case("the next piece has its own 15 delays");
    memset(game.board, 0, sizeof game.board);
    game.current = (Placement){PIECE_O, 0, 4, 1};
    game_advance(&game, fall_time(1));
    CHECK_NUMBER(moves_on_the_ground(&game), MAX_DELAYS + 1);

    check_case("turning on the spot does not delay for ever");
    game = game_with(PIECE_T, 0, 3, -1);
    game_act(&game, MOVE_LEFT);
    long long passed = 0;
    while (settled_cells(&game) == 0 && passed < 60000000) {
        game_act(&game, TURN_CLOCKWISE);
        game_advance(&game, 100000);
        passed += 100000;
    }
    CHECK(passed <= (MAX_DELAYS + 1) * GROUND_TIME + 2 * fall_time(1));

    check_case("lifting a piece and letting it fall into the same row gives no new time");
    game = game_with(PIECE_T, 0, 3, 0);
    game_advance(&game, fall_time(1));
    CHECK(game_act(&game, TURN_CLOCKWISE));
    CHECK(game_act(&game, TURN_COUNTER_CLOCKWISE));
    CHECK_NUMBER(game.current.row, 0);
    game_advance(&game, fall_time(1));
    CHECK_NUMBER(settled_cells(&game), 0);
    game_advance(&game, 1);
    CHECK_NUMBER(settled_cells(&game), 4);

    check_case("a deeper row gives new time, also after a piece that lay on the floor");
    game = game_with(PIECE_O, 0, 4, 0);
    game_advance(&game, 1); /* no time is left for the piece put there by hand */
    CHECK_NUMBER(settled_cells(&game), 4);
    memset(game.board, 0, sizeof game.board);
    game.current = (Placement){PIECE_O, 0, 0, 6};
    game.until_fall = fall_time(1);
    for (int row = 0; row < 5; row++) /* a step under columns 0 to 2 */
        for (int column = 0; column < 3; column++)
            game.board[row][column] = PIECE_J;
    game_advance(&game, fall_time(1));
    CHECK_NUMBER(game.current.row, 5);
    game_advance(&game, GROUND_TIME - 1);
    CHECK(game_act(&game, MOVE_RIGHT));
    CHECK(game_act(&game, MOVE_RIGHT));
    CHECK(game_act(&game, MOVE_RIGHT));
    game_advance(&game, 5 * fall_time(1));
    CHECK_NUMBER(game.current.row, 0);
    game_advance(&game, GROUND_TIME - 1);
    CHECK_NUMBER(settled_cells(&game), 15);
    game_advance(&game, 1);
    CHECK_NUMBER(settled_cells(&game), 19);
}

static void test_points(void)
{
    static const int points[] = {0, 100, 300, 500, 800};
    check_case("points for rows");
    for (int level = 1; level <= FIRST_LEVEL_MAX; level++) {
        for (int rows = 1; rows <= 4; rows++) {
            Game game = game_with(PIECE_I, 1, 2, 0); /* upright in column 4 */
            game.first_level = level;
            for (int row = 0; row < rows; row++)
                fill_row(&game, row, 4, 1);
            CHECK(game_act(&game, HARD_DROP));
            CHECK_NUMBER(game.points, points[rows] * level);
            CHECK_NUMBER(game.rows, rows);
            CHECK_NUMBER(game.phase, CLEARING);
            game_advance(&game, CLEARING_TIME);
            CHECK_NUMBER(game.phase, FALLING);
            CHECK_NUMBER(settled_cells(&game), 4 - rows);
        }
    }

    check_case("the example with 324 points");
    Game game = game_with(PIECE_O, 0, 4, 12);
    fill_row(&game, 0, 4, 2);
    fill_row(&game, 1, 4, 2);
    CHECK(game_act(&game, HARD_DROP));
    CHECK_NUMBER(game.points, 24);
    CHECK_NUMBER(game.phase, FALLING); /* it can still be moved for a moment */
    game_step(&game);
    CHECK_NUMBER(game.points, 324);
    CHECK_NUMBER(game.rows, 2);

    check_case("soft drop");
    game = game_with(PIECE_O, 0, 4, 3);
    for (int i = 0; i < 5; i++)
        game_act(&game, SOFT_DROP);
    CHECK_NUMBER(game.points, 3);
    CHECK_NUMBER(settled_cells(&game), 0);

    check_case("falling alone gives nothing");
    game = game_with(PIECE_O, 0, 4, 3);
    game_advance(&game, 3 * fall_time(1) + GROUND_TIME);
    CHECK_NUMBER(settled_cells(&game), 4);
    CHECK_NUMBER(game.points, 0);

    check_case("rows with a gap between them");
    game = game_with(PIECE_I, 1, 2, 0);
    fill_row(&game, 0, 4, 1);
    fill_row(&game, 1, 3, 2);
    fill_row(&game, 2, 4, 1);
    game.board[5][9] = PIECE_L;
    game_act(&game, HARD_DROP);
    CHECK_NUMBER(game.points, 300);
    game_advance(&game, CLEARING_TIME);
    CHECK_NUMBER(settled_cells(&game), 9 + 1 + 1);
    CHECK_NUMBER(game.board[0][3], NO_PIECE);
    CHECK_NUMBER(game.board[1][4], PIECE_I);
    CHECK_NUMBER(game.board[3][9], PIECE_L);
}

static void test_drop_can_be_corrected(void)
{
    check_case("a dropped piece can be moved until it settles");
    Game game = game_with(PIECE_O, 0, 4, 10);
    CHECK(game_act(&game, HARD_DROP));
    CHECK_NUMBER(game.points, 20);
    CHECK_NUMBER(settled_cells(&game), 0);
    CHECK(game_act(&game, MOVE_LEFT));
    CHECK(game_act(&game, HARD_DROP)); /* the second one settles it */
    CHECK_NUMBER(game.points, 20);
    CHECK_NUMBER(settled_cells(&game), 4);
    CHECK_NUMBER(game.board[0][3], PIECE_O);
}

static void test_clearing_loses_no_key(void)
{
    check_case("a key while completed rows are shown");
    Game game = game_with(PIECE_I, 1, 2, 0);
    fill_row(&game, 0, 4, 1);
    game_act(&game, HARD_DROP);
    CHECK_NUMBER(game.phase, CLEARING);
    const Piece next = game.next[0];
    CHECK(game_act(&game, MOVE_LEFT));
    CHECK_NUMBER(game.phase, FALLING);
    CHECK_NUMBER(game.current.piece, next);
    CHECK_NUMBER(game.current.column, next == PIECE_O ? 3 : 2);
}

static void test_level_and_speed(void)
{
    check_case("ten rows raise the level");
    Game game = game_with(PIECE_I, 1, 2, 0);
    game.rows = 8;
    fill_row(&game, 0, 4, 1);
    game_act(&game, HARD_DROP);
    CHECK_NUMBER(game_level(&game), 1);
    game = game_with(PIECE_I, 1, 2, 0);
    game.rows = 9;
    fill_row(&game, 0, 4, 1);
    game_act(&game, HARD_DROP);
    CHECK_NUMBER(game_level(&game), 2);
    CHECK_NUMBER(game.points, 100); /* counted with the level before */

    check_case("time per row");
    CHECK_NUMBER(fall_time(1), 800000);
    CHECK_NUMBER(fall_time(2) / 1000, 656); /* the table in the README */
    CHECK_NUMBER(fall_time(5) / 1000, 366);
    CHECK_NUMBER(fall_time(20) / 1000, 45);
    CHECK(fall_time(10) > 140000 && fall_time(10) < 160000);
    for (int level = 2; level <= 50; level++)
        CHECK(fall_time(level) < fall_time(level - 1));
    CHECK(fall_time(50) >= 30000);
    CHECK_NUMBER(fall_time(1000000), 30000);

    check_case("the time per row depends on the level only");
    game = game_with(PIECE_O, 0, 4, 18);
    game.first_level = 5;
    game.until_fall = fall_time(5);
    game_advance(&game, 5 * fall_time(5) - 1);
    CHECK_NUMBER(game.current.row, 14);
    game_advance(&game, 1);
    CHECK_NUMBER(game.current.row, 13);
    /* Many small portions are the same as a large one. */
    for (int64_t i = 0; i < fall_time(5); i += 1000)
        game_advance(&game, 1000);
    CHECK_NUMBER(game.current.row, 12);
}

static void test_order(void)
{
    check_case("every group of seven has every piece");
    for (uint64_t seed = 0; seed < 50; seed++) {
        Game game;
        int drawn[14 * 7];
        game_start(&game, seed, 1);
        for (int i = 0; i < 14 * 7; i++) {
            drawn[i] = (int)game.current.piece;
            memset(game.board, 0, sizeof game.board);
            game_act(&game, HARD_DROP);
            game_act(&game, HARD_DROP);
        }
        for (int group = 0; group < 14; group++) {
            unsigned present = 0;
            for (int i = 0; i < 7; i++)
                present |= 1u << drawn[7 * group + i];
            CHECK_NUMBER(present, 0xFE);
        }
    }

    check_case("the order of a seed is fixed");
    Game game;
    char order[15] = "";
    game_start(&game, 2026, 1);
    for (int i = 0; i < 14; i++) {
        order[i] = ".IOTSZJL"[game.current.piece];
        memset(game.board, 0, sizeof game.board);
        game_act(&game, HARD_DROP);
        game_act(&game, HARD_DROP);
    }
    CHECK_TEXT(order, "OJZTILSZTLOSIJ"); /* calculated by a separate script */

    check_case("all first pieces are equally likely");
    int first[8] = {0};
    for (uint64_t seed = 0; seed < 7000; seed++) {
        game_start(&game, seed, 1);
        first[game.current.piece]++;
    }
    for (int piece = PIECE_I; piece <= PIECE_L; piece++)
        CHECK(first[piece] > 850 && first[piece] < 1150); /* 1000, standard deviation 29 */
}

static void test_hold(void)
{
    check_case("hold");
    Game game;
    game_start(&game, 5, 1);
    const Piece first = game.current.piece, second = game.next[0], third = game.next[1];
    CHECK(game_act(&game, TURN_CLOCKWISE));
    CHECK(game_act(&game, HOLD));
    CHECK_NUMBER(game.held, first);
    CHECK_NUMBER(game.current.piece, second);
    CHECK_NUMBER(game.next[0], third);
    CHECK(!game_act(&game, HOLD)); /* once per piece */
    CHECK_NUMBER(game.current.piece, second);
    game_act(&game, HARD_DROP);
    game_act(&game, HARD_DROP);
    CHECK_NUMBER(game.current.piece, third);
    CHECK(game_act(&game, HOLD));
    CHECK_NUMBER(game.current.piece, first);
    CHECK_NUMBER(game.current.turn, 0);
    CHECK_NUMBER(game.held, third);
    CHECK(!game_act(&game, HOLD));
}

static void test_end(void)
{
    check_case("the game is over when a piece does not fit");
    Game game;
    game_start(&game, 1, 1);
    int pieces = 0;
    while (game.phase != OVER && pieces < 100) {
        game_act(&game, HARD_DROP);
        game_act(&game, HARD_DROP);
        pieces++;
    }
    CHECK(pieces >= 7 && pieces < 25); /* all in the middle, never a full row */
    CHECK_NUMBER(game_next_event(&game), -1);
    const Game before = game;
    CHECK(!game_act(&game, MOVE_LEFT));
    CHECK(!game_act(&game, HARD_DROP));
    CHECK(!game_act(&game, HOLD));
    game_advance(&game, 1000000000);
    CHECK(memcmp(&before, &game, sizeof game) == 0);

    check_case("the shadow shows where the piece lands");
    game_start(&game, 1, 1);
    game.board[7][4] = PIECE_J;
    const Placement landing = game_landing(&game);
    CHECK(game_fits(&game, landing));
    game_act(&game, HARD_DROP);
    CHECK(same_cells(landing, game.current));
}

/* Any keys at any time: the rules never leave the board and always end a piece. */
static void test_random_play(void)
{
    check_case("random play");
    uint64_t number = 99;
    for (int round = 0; round < 200; round++) {
        Game game;
        game_start(&game, (uint64_t)round, 1 + round % FIRST_LEVEL_MAX);
        for (int i = 0; i < 3000 && game.phase != OVER; i++) {
            number = number * UINT64_C(6364136223846793005) + 1442695040888963407u;
            game_act(&game, (Action)((number >> 33) % 7));
            game_advance(&game, (int64_t)((number >> 40) % 300000));
            if (game.phase == FALLING && !game_fits(&game, game.current)) {
                CHECK(!"the current piece overlaps");
                return;
            }
        }
        CHECK(game.points >= 0);
    }
}

int main(void)
{
    test_shapes();
    test_turning();
    test_walls_and_floor();
    test_pushing_away();
    test_ground_time();
    test_points();
    test_drop_can_be_corrected();
    test_clearing_loses_no_key();
    test_level_and_speed();
    test_order();
    test_hold();
    test_end();
    test_random_play();
    return check_finish();
}
