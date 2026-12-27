#include "check.h"
#include "picture.h"
#include "screen.h"

#include <stdio.h>
#include <string.h>

static KeyMap keys;
static char text[SCREEN_TEXT];

/* The picture as lines of text, without blanks at their ends. */
static const char *as_text(const Picture *picture)
{
    static char lines[FULL_HEIGHT * (FULL_WIDTH + 1) + 1];
    char *end = lines;
    for (int y = 0; y < picture->height; y++) {
        char *line = end;
        for (int x = 0; x < picture->width; x++)
            *end++ = picture->glyphs[y][x].sign;
        while (end > line && end[-1] == ' ')
            end--;
        *end++ = '\n';
    }
    *end = '\0';
    return lines;
}

static Game example(void)
{
    Game game;
    game_start(&game, 2026, 3); /* O J Z T I */
    game_act(&game, HOLD);
    game.points = 1234;
    game.rows = 17;
    for (int column = 0; column < 9; column++)
        game.board[0][column] = PIECE_S;
    game_advance(&game, 4 * fall_time(3)); /* row 17 means level 4 */
    return game;
}

static void test_full(void)
{
    static const char expected[] =
        "                           |                    |    Next\n"
        "  T E T R I S              |                    |\n"
        "                           |                    |    ZZZZ\n"
        "                           |      JJ            |      ZZZZ\n"
        "  Points           1234    |      JJJJJJ        |\n"
        "  Best             5000    |                    |      TT\n"
        "                           |                    |    TTTTTT\n"
        "  Level               4    |                    |\n"
        "  Rows               17    |                    |    IIIIIIII\n"
        "                           |                    |\n"
        "                           |                    |\n"
        "  Hold                     |                    |\n"
        "                           |                    |    j a left   move left\n"
        "  OOOO                     |                    |    l d right  move right\n"
        "  OOOO                     |                    |    k z        turn left\n"
        "                           |                    |    x up       turn right\n"
        "                           |                    |    s down     one row down\n"
        "                           |      ::            |    space      drop\n"
        "                           |      ::::::        |    c          hold\n"
        "                           |SSSSSSSSSSSSSSSSSS  |    p          pause\n"
        "                           +--------------------+    q          end\n"
        "                                                     ?          help\n"
        "\n"
        "\n";
    check_case("full layout");
    Game game = example();
    View view = {&game, &keys, MODE_PLAY, true, 5000};
    Picture picture;
    picture_draw(&picture, &view, 80, 24);
    CHECK_TEXT(as_text(&picture), expected);
    picture_draw(&picture, &view, 300, 200);
    CHECK_TEXT(as_text(&picture), expected);
    view.best = 7;
    picture_draw(&picture, &view, 80, 24);
    CHECK_CONTAINS(as_text(&picture), "Best             1234");
}

static void test_compact(void)
{
    static const char expected[] =
        "|                    | Points\n"
        "|                    | 1234\n"
        "|                    |\n"
        "|      []            | Level 4\n"
        "|      [][][]        | Rows  17\n"
        "|                    |\n"
        "|                    | Hold\n"
        "|                    | [][]\n"
        "|                    | [][]\n"
        "|                    |\n"
        "|                    | Next\n"
        "|                    | [][]\n"
        "|                    |   [][]\n"
        "|                    |\n"
        "|                    |   []\n"
        "|                    | [][][]\n"
        "|                    |\n"
        "|      ::            | [][][][]\n"
        "|      ::::::        |\n"
        "|[][][][][][][][][]  |\n"
        "+--------------------+ ? help\n";
    check_case("compact layout");
    Game game = example();
    const View view = {&game, &keys, MODE_PLAY, false, 0};
    Picture picture;
    static const int sizes[][2] = {{36, 21}, {79, 24}, {80, 23}, {200, 21}};
    for (int i = 0; i < 4; i++) {
        picture_draw(&picture, &view, sizes[i][0], sizes[i][1]);
        CHECK_TEXT(as_text(&picture), expected);
    }
}

static void test_too_small(void)
{
    check_case("too small");
    Game game = example();
    const View view = {&game, &keys, MODE_PLAY, false, 0};
    Picture picture;
    CHECK(picture_possible(36, 21) && !picture_possible(35, 21) && !picture_possible(36, 20));
    picture_draw(&picture, &view, 35, 50);
    CHECK_TEXT(as_text(&picture), "Paused\nneeds 36x21\nhas 35x50\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n");
    for (int columns = 1; columns < 40; columns++)
        for (int rows = 1; rows < 25; rows++) {
            picture_draw(&picture, &view, columns, rows);
            CHECK(picture.width <= columns && picture.height <= rows);
        }
}

static void test_pause_and_help(void)
{
    check_case("pause hides the board");
    Game game = example();
    View view = {&game, &keys, MODE_PAUSE, false, 0};
    Picture picture;
    for (int compact = 0; compact < 2; compact++) {
        picture_draw(&picture, &view, compact ? 40 : 80, 24);
        CHECK_CONTAINS(as_text(&picture), "PAUSED");
        CHECK_CONTAINS(as_text(&picture), "p     continue");
        CHECK_CONTAINS(as_text(&picture), "q     end");
        CHECK(strstr(as_text(&picture), "[]") == NULL);
        CHECK(strstr(as_text(&picture), "::") == NULL);
    }

    check_case("help lists the keys that work");
    KeyMap other;
    CHECK(keymap_set(&other, "azd qp") == NULL);
    view.mode = MODE_HELP;
    view.keys = &other;
    for (int compact = 0; compact < 2; compact++) {
        picture_draw(&picture, &view, compact ? 40 : 80, 24);
        const char *lines = as_text(&picture);
        CHECK_CONTAINS(lines, "|a left  move left");
        CHECK_CONTAINS(lines, "|z       turn left");
        CHECK_CONTAINS(lines, "|d right move right");
        CHECK_CONTAINS(lines, "|q       pause");
        CHECK_CONTAINS(lines, "|p       end");
        CHECK_CONTAINS(lines, "continue with q");
        CHECK(strstr(lines, "[]") == NULL);
    }
    CHECK(keymap_set(&other, "jkl xs") == NULL); /* x and s are pause and end now */
    picture_draw(&picture, &view, 40, 24);
    CHECK_CONTAINS(as_text(&picture), "|up      turn right");
    CHECK_CONTAINS(as_text(&picture), "|down    one row down");

    check_case("only a key for the help that works");
    view.mode = MODE_PLAY;
    CHECK(keymap_set(&other, "?kl pq") == NULL);
    picture_draw(&picture, &view, 80, 24);
    CHECK_CONTAINS(as_text(&picture), "h          help");
    picture_draw(&picture, &view, 40, 24);
    CHECK_CONTAINS(as_text(&picture), "+ h help");
    CHECK(keymap_set(&other, "?hl pq") == NULL);
    for (int compact = 0; compact < 2; compact++) {
        picture_draw(&picture, &view, compact ? 40 : 80, 24);
        CHECK(strstr(as_text(&picture), "help") == NULL);
    }
}

static void test_full_rows_are_shown(void)
{
    check_case("completed rows");
    Game game;
    game_start(&game, 1, 1);
    for (int column = 0; column < COLUMNS; column++)
        game.board[0][column] = column == 4 ? NO_PIECE : PIECE_T;
    game.current = (Placement){PIECE_I, 1, 2, 0};
    game_act(&game, HARD_DROP);
    const View view = {&game, &keys, MODE_PLAY, false, 0};
    Picture picture;
    picture_draw(&picture, &view, 80, 24);
    CHECK_CONTAINS(as_text(&picture), "|====================|");
    CHECK_CONTAINS(as_text(&picture), "|        []          |");
}

static void test_changes_only(void)
{
    check_case("only changes are written");
    Game game = example();
    const View view = {&game, &keys, MODE_PLAY, false, 0};
    Picture picture;
    Screen screen;
    memset(&screen, 0, sizeof screen);
    screen.colours = true;
    picture_draw(&picture, &view, 80, 24);
    size_t length = screen_update(&screen, &picture, 80, 24, text);
    CHECK(length > 500 && length < SCREEN_TEXT);
    CHECK_CONTAINS(text, "\033[2J");
    CHECK_CONTAINS(text, "\033[0;30;42m[]");
    CHECK_NUMBER(screen_update(&screen, &picture, 80, 24, text), 0);
    game_step(&game); /* one row down */
    picture_draw(&picture, &view, 80, 24);
    length = screen_update(&screen, &picture, 80, 24, text);
    CHECK(length > 0 && length < 200);
    CHECK(strstr(text, "\033[2J") == NULL);
    CHECK(length >= 4 && strcmp(text + length - 4, "\033[0m") == 0); /* leaves no colour behind */

    check_case("another size draws everything again");
    screen_update(&screen, &picture, 100, 30, text);
    CHECK_CONTAINS(text, "\033[2J");
    CHECK_CONTAINS(text, "\033[5;13H\033[0;1mT"); /* row 3 and column 10 further, in the middle */

    check_case("without colours there are no styles");
    screen.colours = false;
    screen_forget(&screen);
    CHECK(screen_update(&screen, &picture, 80, 24, text) > 500);
    CHECK_CONTAINS(text, "\033[2J");
    for (const char *at = strchr(text, '\033'); at != NULL; at = strchr(at + 1, '\033')) {
        const char *end = at + 2 + strspn(at + 2, "0123456789;");
        CHECK(*end == 'H' || *end == 'J');
    }

    check_case("the worst picture fits into the buffer");
    screen.colours = true;
    screen_forget(&screen);
    for (int y = 0; y < FULL_HEIGHT; y++)
        for (int x = 0; x < FULL_WIDTH; x++)
            picture.glyphs[y][x] = (Glyph){(x + y) % 2 ? 'x' : ' ', (unsigned char)((x + y) % 2 ? PIECE_I : STYLE_PLAIN)};
    length = screen_update(&screen, &picture, 9999, 9999, text);
    CHECK(length < SCREEN_TEXT - 100);
}

int main(void)
{
    keymap_set(&keys, default_keys);
    test_full();
    test_compact();
    test_too_small();
    test_pause_and_help();
    test_full_rows_are_shown();
    test_changes_only();
    return check_finish();
}
