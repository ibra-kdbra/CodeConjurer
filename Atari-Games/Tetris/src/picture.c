#include "picture.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { BOARD_WIDTH = 2 * COLUMNS, WALL_WIDTH = 1 };

/* The full picture: what counts at the left, the board with its two walls, what comes next and the keys at the right. */
enum {
    MARGIN = 2,
    GAP = 4,
    COUNTS_WIDTH = 21,
    FULL_BOARD_X = MARGIN + COUNTS_WIDTH + GAP,
    FULL_SIDE_X = FULL_BOARD_X + BOARD_WIDTH + 2 * WALL_WIDTH + GAP
};

char piece_letter(Piece piece)
{
    return ".IOTSZJL"[piece];
}

const char *piece_text(Piece piece, bool letters)
{
    static const char *const names[] = {"  ", "II", "OO", "TT", "SS", "ZZ", "JJ", "LL"};
    return letters ? names[piece] : "[]";
}

bool picture_possible(int columns, int rows)
{
    return columns >= COMPACT_WIDTH && rows >= COMPACT_HEIGHT;
}

static void put(Picture *picture, int x, int y, int style, const char *text)
{
    if (y < 0 || y >= picture->height)
        return;
    for (; *text != '\0' && x < picture->width; text++, x++) {
        picture->glyphs[y][x].sign = *text;
        picture->glyphs[y][x].style = (unsigned char)style;
    }
}

__attribute__((format(printf, 5, 6)))
static void putf(Picture *picture, int x, int y, int style, const char *format, ...)
{
    char text[FULL_WIDTH + 1];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(text, sizeof text, format, arguments);
    va_end(arguments);
    put(picture, x, y, style, text);
}

static void clear(Picture *picture, int width, int height)
{
    picture->width = width;
    picture->height = height;
    for (int y = 0; y < FULL_HEIGHT; y++)
        for (int x = 0; x < FULL_WIDTH; x++)
            picture->glyphs[y][x] = (Glyph){' ', STYLE_PLAIN};
}

typedef struct {
    char text[8];
} KeyName;

static KeyName key_name(char key)
{
    KeyName name = {"space"};
    if (key != ' ') {
        name.text[0] = key;
        name.text[1] = '\0';
    }
    return name;
}

/* One line of the list of keys: the six classic keys can be other ones than usual. */
typedef struct {
    char keys[24];
    const char *effect;
} HelpLine;

enum { HELP_LINES = 9 };

static void list_keys(const KeyMap *map, HelpLine lines[HELP_LINES])
{
    /* The other keys of an action are listed only if they were not chosen for something else. */
    static const struct {
        int classic; /* index in the KeyMap, or -1 */
        char other;
        const char *arrows;
        Key key;
        const char *effect;
    } actions[HELP_LINES] = {
        {0, 'a', "left", KEY_LEFT, "move left"},
        {2, 'd', "right", KEY_RIGHT, "move right"},
        {1, 'z', "", KEY_TURN_LEFT, "turn left"},
        {-1, 'x', "up", KEY_TURN_RIGHT, "turn right"},
        {-1, 's', "down", KEY_DOWN, "one row down"},
        {3, '\0', "", KEY_DROP, "drop"},
        {-1, 'c', "", KEY_HOLD, "hold"},
        {4, '\0', "", KEY_PAUSE, "pause"},
        {5, '\0', "", KEY_END, "end"},
    };
    for (int i = 0; i < HELP_LINES; i++) {
        const char classic = actions[i].classic >= 0 ? map->classic[actions[i].classic] : '\0';
        const char other = actions[i].other;
        const bool other_works = other != '\0' && other != classic
                                 && keymap_find(map, (unsigned char)other) == actions[i].key;
        const KeyName first = key_name(classic);
        const char second[] = {other_works ? other : '\0', '\0'};
        const char *const parts[] = {classic != '\0' ? first.text : "", second,
                                     actions[i].arrows};
        lines[i].keys[0] = '\0';
        for (int part = 0; part < 3; part++) {
            if (parts[part][0] == '\0')
                continue;
            if (lines[i].keys[0] != '\0')
                strcat(lines[i].keys, " ");
            strcat(lines[i].keys, parts[part]);
        }
        lines[i].effect = actions[i].effect;
    }
}

static void draw_piece(Picture *picture, int x, int y, Piece piece, bool letters)
{
    if (piece == NO_PIECE) {
        put(picture, x, y, STYLE_PLAIN, "-");
        return;
    }
    const Placement placement = {piece, 0, 0, 0};
    Cell cells[PIECE_CELLS];
    placement_cells(placement, cells);
    int highest = 0;
    for (int i = 0; i < PIECE_CELLS; i++)
        if (cells[i].row > highest)
            highest = cells[i].row;
    for (int i = 0; i < PIECE_CELLS; i++)
        put(picture, x + 2 * cells[i].column, y + highest - cells[i].row, (int)piece,
            piece_text(piece, letters));
}

/* Rows 0 to 19 are the board, row 20 is the floor; `x` is the left wall. */
static void draw_board(Picture *picture, const View *view, int x)
{
    const Game *game = view->game;
    for (int y = 0; y < VISIBLE_ROWS; y++) {
        put(picture, x, y, STYLE_PLAIN, "|");
        put(picture, x + 1 + BOARD_WIDTH, y, STYLE_PLAIN, "|");
    }
    put(picture, x, VISIBLE_ROWS, STYLE_PLAIN, "+--------------------+");

    if (view->mode == MODE_PAUSE) {
        put(picture, x + 8, 7, STYLE_STRONG, "PAUSED");
        put(picture, x + 3, 10, STYLE_PLAIN, key_name(view->keys->classic[4]).text);
        put(picture, x + 9, 10, STYLE_PLAIN, "continue");
        put(picture, x + 3, 11, STYLE_PLAIN, key_name(view->keys->classic[5]).text);
        put(picture, x + 9, 11, STYLE_PLAIN, "end");
        return;
    }
    if (view->mode == MODE_HELP) {
        HelpLine lines[HELP_LINES];
        list_keys(view->keys, lines);
        put(picture, x + 9, 1, STYLE_STRONG, "KEYS");
        for (int i = 0; i < HELP_LINES; i++) {
            putf(picture, x + 1, 3 + i, STYLE_PLAIN, "%-8s", lines[i].keys);
            putf(picture, x + 9, 3 + i, STYLE_PLAIN, "%s", lines[i].effect);
        }
        put(picture, x + 2, 14, STYLE_PLAIN, "Full rows vanish.");
        put(picture, x + 2, 15, STYLE_PLAIN, "Dots show where the");
        put(picture, x + 2, 16, STYLE_PLAIN, "piece will land.");
        put(picture, x + 2, 18, STYLE_PLAIN, "continue with");
        put(picture, x + 16, 18, STYLE_PLAIN, key_name(view->keys->classic[4]).text);
        return;
    }

    for (int row = 0; row < VISIBLE_ROWS; row++) {
        const bool full = game->phase == CLEARING && (game->full_rows & (UINT32_C(1) << row));
        for (int column = 0; column < COLUMNS; column++) {
            const Piece piece = (Piece)game->board[row][column];
            if (piece == NO_PIECE)
                continue;
            put(picture, x + 1 + 2 * column, VISIBLE_ROWS - 1 - row, full ? STYLE_FULL_ROW : (int)piece,
                full ? "==" : piece_text(piece, view->letters));
        }
    }
    if (game->phase == CLEARING)
        return;
    const struct {
        Placement placement;
        int style;
        const char *text;
    } layers[] = {
        {game_landing(game), STYLE_PLAIN, "::"},
        {game->current, (int)game->current.piece, piece_text(game->current.piece, view->letters)},
    };
    for (int layer = 0; layer < 2; layer++) {
        Cell cells[PIECE_CELLS];
        placement_cells(layers[layer].placement, cells);
        for (int i = 0; i < PIECE_CELLS; i++)
            if (cells[i].row < VISIBLE_ROWS)
                put(picture, x + 1 + 2 * cells[i].column, VISIBLE_ROWS - 1 - cells[i].row,
                    layers[layer].style, layers[layer].text);
    }
}

static void draw_full(Picture *picture, const View *view)
{
    const Game *game = view->game;
    const bool hidden = view->mode != MODE_PLAY;
    clear(picture, FULL_WIDTH, FULL_HEIGHT);
    put(picture, MARGIN, 1, STYLE_STRONG, "T E T R I S");
    putf(picture, MARGIN, 4, STYLE_PLAIN, "Points %14lld", game->points);
    putf(picture, MARGIN, 5, STYLE_PLAIN, "Best   %14lld", view->best > game->points ? view->best : game->points);
    putf(picture, MARGIN, 7, STYLE_PLAIN, "Level  %14d", game_level(game));
    putf(picture, MARGIN, 8, STYLE_PLAIN, "Rows   %14ld", game->rows);
    put(picture, MARGIN, 11, STYLE_PLAIN, "Hold");
    if (!hidden)
        draw_piece(picture, MARGIN, 13, game->held, view->letters);

    draw_board(picture, view, FULL_BOARD_X);

    put(picture, FULL_SIDE_X, 0, STYLE_PLAIN, "Next");
    if (!hidden)
        for (int i = 0; i < PREVIEW; i++)
            draw_piece(picture, FULL_SIDE_X, 2 + 3 * i, game->next[i], view->letters);
    HelpLine lines[HELP_LINES];
    list_keys(view->keys, lines);
    for (int i = 0; i < HELP_LINES; i++)
        putf(picture, FULL_SIDE_X, 12 + i, STYLE_PLAIN, "%-10s %s", lines[i].keys, lines[i].effect);
    const char help = keymap_help(view->keys);
    if (help != '\0')
        putf(picture, FULL_SIDE_X, 12 + HELP_LINES, STYLE_PLAIN, "%-10c %s", help, "help");
}

static void draw_compact(Picture *picture, const View *view)
{
    const Game *game = view->game;
    const bool hidden = view->mode != MODE_PLAY;
    const int side = BOARD_WIDTH + 3;
    clear(picture, COMPACT_WIDTH, COMPACT_HEIGHT);
    draw_board(picture, view, 0);
    put(picture, side, 0, STYLE_PLAIN, "Points");
    putf(picture, side, 1, STYLE_PLAIN, "%lld", game->points);
    putf(picture, side, 3, STYLE_PLAIN, "Level %d", game_level(game));
    putf(picture, side, 4, STYLE_PLAIN, "Rows  %ld", game->rows);
    put(picture, side, 6, STYLE_PLAIN, "Hold");
    put(picture, side, 10, STYLE_PLAIN, "Next");
    if (!hidden) {
        draw_piece(picture, side, 7, game->held, view->letters);
        for (int i = 0; i < PREVIEW; i++)
            draw_piece(picture, side, 11 + 3 * i, game->next[i], view->letters);
    }
    const char help = keymap_help(view->keys);
    if (help != '\0')
        putf(picture, side, 20, STYLE_PLAIN, "%c help", help);
}

static void draw_request(Picture *picture, int columns, int rows)
{
    clear(picture, columns < FULL_WIDTH ? columns : FULL_WIDTH, rows < FULL_HEIGHT ? rows : FULL_HEIGHT);
    putf(picture, 0, 0, STYLE_PLAIN, "Paused");
    putf(picture, 0, 1, STYLE_PLAIN, "needs %dx%d", COMPACT_WIDTH, COMPACT_HEIGHT);
    putf(picture, 0, 2, STYLE_PLAIN, "has %dx%d", columns, rows);
}

void picture_draw(Picture *picture, const View *view, int columns, int rows)
{
    if (columns >= FULL_WIDTH && rows >= FULL_HEIGHT)
        draw_full(picture, view);
    else if (picture_possible(columns, rows))
        draw_compact(picture, view);
    else
        draw_request(picture, columns, rows);
}
