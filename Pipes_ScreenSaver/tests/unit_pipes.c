/* Tests of the pipes and the command line. */
#include "unit.h"

#include "check.h"
#include "compare.h"

#include "number.h"
#include "options.h"
#include "painter.h"
#include "plumbing.h"
#include "style.h"

#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct plumbing_rules usual = {
    .pipes = 1, .turn = 20 * NUMBER_ONE, .fill = 100,
    .colour = { 0x99, 0x19, 0x99 }, .variance = 25, .palette = PALETTE_24BIT,
};

static void begin(struct plumbing *plumbing, const struct plumbing_rules *rules, uint64_t seed,
                  int columns, int rows)
{
    if (!plumbing_start(plumbing, rules, seed) || !plumbing_resize(plumbing, columns, rows))
        abort();
    plumbing_begin(plumbing);
}

/* The picture as text; valid until the next call. */
static const char *text_of(const struct picture *picture, enum style style)
{
    static struct text text;

    text_clear(&text);
    picture_text(picture, style_glyphs(style), false, false, &text);
    text_add(&text, "", 1);
    if (text.failed)
        abort();
    return text.bytes;
}

/* All sets of open sides that occur, with their characters in every style. */
static const struct {
    unsigned sides;
    const char *glyphs[5];
} shapes[] = {
    { OPEN(LEFT) | OPEN(RIGHT), { "━", "─", "─", "═", "-" } },
    { OPEN(UP) | OPEN(DOWN), { "┃", "│", "│", "║", "|" } },
    { OPEN(RIGHT) | OPEN(DOWN), { "┏", "┌", "╭", "╔", "+" } },
    { OPEN(LEFT) | OPEN(DOWN), { "┓", "┐", "╮", "╗", "+" } },
    { OPEN(RIGHT) | OPEN(UP), { "┗", "└", "╰", "╚", "+" } },
    { OPEN(LEFT) | OPEN(UP), { "┛", "┘", "╯", "╝", "+" } },
    { OPEN(UP) | OPEN(DOWN) | OPEN(RIGHT), { "┣", "├", "├", "╠", "+" } },
    { OPEN(UP) | OPEN(DOWN) | OPEN(LEFT), { "┫", "┤", "┤", "╣", "+" } },
    { OPEN(LEFT) | OPEN(RIGHT) | OPEN(DOWN), { "┳", "┬", "┬", "╦", "+" } },
    { OPEN(LEFT) | OPEN(RIGHT) | OPEN(UP), { "┻", "┴", "┴", "╩", "+" } },
    { OPEN(UP) | OPEN(RIGHT) | OPEN(DOWN) | OPEN(LEFT), { "╋", "┼", "┼", "╬", "+" } },
};
#define SHAPES 11
#define PIECES 6 /* the first ones, which a single piece can have */

static const char *glyph_of(unsigned sides, enum style style)
{
    for (int i = 0; i < SHAPES; ++i)
        if (shapes[i].sides == sides)
            return shapes[i].glyphs[style];
    return " ";
}

void test_styles(void)
{
    static const char *const names[] = { "heavy", "light", "round", "double", "ascii" };
    enum style style;

    for (int i = 0; i < 5; ++i) {
        if (!CHECK(style_name(names[i], &style)))
            continue;
        CHECK_NUMBER(style, i);
        for (unsigned sides = 0; sides < SIDE_SETS; ++sides) {
            const struct glyph *glyph = &style_glyphs(style)[sides];
            check_case("style %s, sides %u", names[i], sides);
            CHECK_TEXT(glyph->bytes, glyph_of(sides, style));
            CHECK_NUMBER(glyph->size, strlen(glyph->bytes));
        }
    }
    CHECK(!style_name("", &style) && !style_name("Heavy", &style) && !style_name("auto", &style));
    CHECK(locale_is_utf8());
    CHECK(setlocale(LC_CTYPE, "C") != NULL);
    CHECK(!locale_is_utf8());
    CHECK(setlocale(LC_CTYPE, "C.UTF-8") != NULL || setlocale(LC_CTYPE, "en_US.UTF-8") != NULL);
}

/* Lays pieces with the decisions s (straight), l and r from a place that counts
 * from 1. */
static void lay_all(struct plumbing *plumbing, int column, int row, enum direction direction,
                    const char *decisions)
{
    struct pipe *pipe = &plumbing->pipes[0];

    pipe->column = column - 1;
    pipe->row = row - 1;
    pipe->direction = direction;
    for (; *decisions != '\0'; ++decisions)
        plumbing_lay(plumbing, pipe,
                     *decisions == 'l' ? TURN_LEFT : *decisions == 'r' ? TURN_RIGHT : TURN_NONE);
}

void test_examples(void)
{
    struct plumbing_rules rules = usual;
    struct plumbing plumbing;

    begin(&plumbing, &rules, 1, 8, 6);
    lay_all(&plumbing, 2, 3, RIGHT, "sssrsrrsssss");
    CHECK_TEXT(text_of(&plumbing.picture, STYLE_HEAVY),
               "   ┃    \n"
               "   ┃    \n"
               " ━━┃┓   \n"
               "   ┃┃   \n"
               "   ┗┛   \n"
               "   ┃    \n");
    plumbing_free(&plumbing);

    rules.join = true;
    begin(&plumbing, &rules, 1, 8, 6);
    lay_all(&plumbing, 2, 3, RIGHT, "sssrsrrsssss");
    CHECK_TEXT(text_of(&plumbing.picture, STYLE_HEAVY),
               "   ┃    \n"
               "   ┃    \n"
               " ━━╋┓   \n"
               "   ┃┃   \n"
               "   ┗┛   \n"
               "   ┃    \n");
    plumbing_free(&plumbing);

    /* A bend at the edge stays visible. */
    for (int join = 0; join < 2; ++join) {
        rules.join = join == 1;
        begin(&plumbing, &rules, 1, 6, 4);
        lay_all(&plumbing, 5, 2, RIGHT, "srsls");
        CHECK_TEXT(text_of(&plumbing.picture, STYLE_HEAVY),
                   "      \n"
                   "    ━┓\n"
                   "     ┃\n"
                   "━    ┗\n");
        plumbing_free(&plumbing);
    }
}

/* The next place in a direction, written out for every case. */
static void next_place(int *column, int *row, enum direction direction, int columns, int rows)
{
    switch (direction) {
    case UP:
        *row = *row == 0 ? rows - 1 : *row - 1;
        break;
    case DOWN:
        *row = *row == rows - 1 ? 0 : *row + 1;
        break;
    case LEFT:
        *column = *column == 0 ? columns - 1 : *column - 1;
        break;
    case RIGHT:
        *column = *column == columns - 1 ? 0 : *column + 1;
        break;
    }
}

static enum direction opposite(enum direction direction)
{
    static const enum direction opposites[] = { [UP] = DOWN, [DOWN] = UP, [LEFT] = RIGHT, [RIGHT] = LEFT };
    return opposites[direction];
}

static enum direction turned(enum direction direction, enum turn turn)
{
    static const enum direction left[] = { [UP] = LEFT, [LEFT] = DOWN, [DOWN] = RIGHT, [RIGHT] = UP };
    static const enum direction right[] = { [UP] = RIGHT, [RIGHT] = DOWN, [DOWN] = LEFT, [LEFT] = UP };
    return turn == TURN_NONE ? direction : turn == TURN_LEFT ? left[direction] : right[direction];
}

/* Every place, direction and decision in small windows. Among them are all edges
 * and corners. */
void test_edges(void)
{
    static const int sizes[][2] = { { 5, 4 }, { 1, 1 }, { 1, 9 }, { 9, 1 }, { 2, 2 } };

    for (int s = 0; s < 5; ++s) {
        int columns = sizes[s][0], rows = sizes[s][1];
        for (int place = 0; place < columns * rows; ++place) {
            for (int way = 0; way < 4 * 3; ++way) {
                enum direction direction = (enum direction)(way / 3);
                enum turn turn = (enum turn)(way % 3);
                enum direction after = turned(direction, turn);
                struct plumbing plumbing;
                int column = place % columns, row = place / columns;
                ink before;

                check_case("%dx%d, column %d, row %d, direction %d, turn %d", columns, rows, column + 1,
                           row + 1, (int)direction, (int)turn);
                begin(&plumbing, &usual, 1, columns, rows);
                struct pipe *pipe = &plumbing.pipes[0];
                before = pipe->ink;
                pipe->column = column;
                pipe->row = row;
                pipe->direction = direction;
                plumbing_lay(&plumbing, pipe, turn);

                CHECK_NUMBER(picture_at(&plumbing.picture, column, row)->glyph,
                             OPEN(opposite(direction)) | OPEN(after));
                CHECK(picture_at(&plumbing.picture, column, row)->ink == before);
                CHECK_NUMBER(plumbing.covered, 1);
                CHECK_NUMBER(pipe->direction, after);
                bool leaves = (after == UP && row == 0) || (after == DOWN && row == rows - 1)
                           || (after == LEFT && column == 0) || (after == RIGHT && column == columns - 1);
                CHECK((pipe->ink != before) == leaves);
                next_place(&column, &row, after, columns, rows);
                CHECK_NUMBER(pipe->column, column);
                CHECK_NUMBER(pipe->row, row);
                plumbing_free(&plumbing);
            }
        }
    }
}

/* Follows all pipes and draws the same picture in a simple way of its own. */
static void observe(const struct plumbing_rules *rules, uint64_t seed, int columns, int rows,
                    long *passages, long *equal_colours)
{
    struct plumbing plumbing;
    struct picture own = { 0 };
    struct pipe *old = calloc((size_t)rules->pipes, sizeof *old);

    if (old == NULL || !picture_resize(&own, columns, rows))
        abort();
    if (!plumbing_start(&plumbing, rules, seed) || !plumbing_resize(&plumbing, columns, rows))
        abort();
    for (int picture = 0; picture < 1000; ++picture) {
        if (plumbing.begin || plumbing_full(&plumbing)) {
            plumbing_begin(&plumbing);
            picture_clear(&own);
        }
        CHECK(!plumbing_full(&plumbing));
        memcpy(old, plumbing.pipes, (size_t)rules->pipes * sizeof *old);
        plumbing_step(&plumbing);

        for (int i = 0; i < rules->pipes; ++i) {
            const struct pipe *pipe = &plumbing.pipes[i];
            int column = old[i].column, row = old[i].row;
            struct cell *cell = picture_at(&own, column, row);
            unsigned sides = OPEN(opposite(old[i].direction)) | OPEN(pipe->direction);
            CHECK(pipe->direction != opposite(old[i].direction)); /* never back */
            cell->glyph = rules->join ? cell->glyph | sides : sides;
            cell->ink = old[i].ink;

            /* The next piece is where the open side points, and is open towards
             * this one, because its first side is opposite to the direction. */
            next_place(&column, &row, pipe->direction, columns, rows);
            CHECK(pipe->column == column && pipe->row == row);
            bool passed = (pipe->direction == UP && row == rows - 1)
                       || (pipe->direction == DOWN && row == 0)
                       || (pipe->direction == LEFT && column == columns - 1)
                       || (pipe->direction == RIGHT && column == 0);
            if (passed) {
                ++*passages;
                *equal_colours += pipe->ink == old[i].ink;
            } else {
                CHECK(pipe->ink == old[i].ink);
            }
        }
        if (!CHECK(same_picture(&own, &plumbing.picture)))
            break;
        size_t covered = 0;
        for (size_t i = 0; i < picture_places(&own); ++i)
            covered += own.cells[i].glyph != 0;
        CHECK_NUMBER(plumbing.covered, covered);
        CHECK(plumbing_full(&plumbing)
              == (rules->fill < 100 && covered * 100 >= picture_places(&own) * (size_t)rules->fill));
    }
    plumbing_free(&plumbing);
    picture_free(&own);
    free(old);
}

void test_rules(void)
{
    static const int narrow[][2] = { { 1, 1 }, { 1, 9 }, { 9, 1 }, { 2, 2 } };
    struct random random = random_start(77);
    long passages = 0, equal_colours = 0;

    for (int i = 0; i < 240; ++i) {
        struct plumbing_rules rules = usual;
        int columns = random_between(&random, 1, 40), rows = random_between(&random, 1, 20);
        if (i < 16) {
            columns = narrow[i % 4][0];
            rows = narrow[i % 4][1];
        }
        rules.pipes = i % 3 == 0 ? 1 : random_between(&random, 1, 30);
        rules.turn = i % 10 == 0 ? 0 : i % 10 == 1 ? PLUMBING_ALWAYS : random_below(&random, PLUMBING_ALWAYS);
        rules.fill = i % 4 == 0 ? 100 : random_between(&random, 1, 99);
        rules.join = i % 2 == 0;
        rules.variance = 120; /* so many colours that two are hardly ever equal */
        rules.colour = (struct colour){ 128, 128, 128 };
        check_case("combination %d: %dx%d, %d pipes, fill %d", i, columns, rows, rules.pipes, rules.fill);
        observe(&rules, random_next(&random), columns, rows, &passages, &equal_colours);
    }
    check_case("%ld passages through an edge", passages);
    CHECK(passages > 10000);
    CHECK(equal_colours <= 3);
}

/* With a million pieces, the limits for the two sides are nine standard deviations
 * wide, so the result does not hang on a lucky seed. */
void test_bends(void)
{
    enum { ALL = 1000000 };
    struct plumbing_rules rules = usual;
    struct plumbing plumbing;
    static const uint64_t turns[] = { 0, 20 * NUMBER_ONE, PLUMBING_ALWAYS };

    for (int i = 0; i < 3; ++i) {
        int left = 0, right = 0;
        rules.turn = turns[i];
        begin(&plumbing, &rules, 5, 80, 24);
        for (int k = 0; k < ALL; ++k) {
            enum direction before = plumbing.pipes[0].direction;
            plumbing_step(&plumbing);
            left += plumbing.pipes[0].direction == turned(before, TURN_LEFT);
            right += plumbing.pipes[0].direction == turned(before, TURN_RIGHT);
        }
        check_case("%d to the left, %d to the right", left, right);
        if (i == 0)
            CHECK(left + right == 0);
        else if (i == 1)
            CHECK(left + right >= ALL / 100 * 19 && left + right <= ALL / 100 * 21);
        else
            CHECK(left + right == ALL);
        CHECK(i == 0 || (left >= (left + right) / 100 * 49 && left <= (left + right) / 100 * 51));
        plumbing_free(&plumbing);
    }
}

/* Places and directions at the beginning are equally likely. */
void test_begin(void)
{
    struct plumbing_rules rules = usual;
    struct plumbing plumbing;
    int counts[5 * 3 * 4] = { 0 };
    double sum = 0, expected = 200 * 1000 / 60.0;

    rules.pipes = 1000;
    begin(&plumbing, &rules, 3, 5, 3);
    for (int round = 0; round < 200; ++round) {
        for (int i = 0; i < 1000; ++i) {
            const struct pipe *pipe = &plumbing.pipes[i];
            ++counts[(pipe->row * 5 + pipe->column) * 4 + (int)pipe->direction];
        }
        plumbing_begin(&plumbing);
    }
    for (int i = 0; i < 60; ++i)
        sum += (counts[i] - expected) * (counts[i] - expected) / expected;
    /* chi-square with 59 degrees of freedom: 98.3 is exceeded once in 1000 */
    check_case("chi-square %g", sum);
    CHECK(sum < 98.3);
    plumbing_free(&plumbing);
}

/* Lays a piece with these open sides at the only place of the window. */
static void lay_shape(struct plumbing *plumbing, unsigned sides)
{
    struct pipe *pipe = &plumbing->pipes[0];

    for (int way = 0; way < 4 * 3; ++way) {
        enum direction direction = (enum direction)(way / 3);
        if ((OPEN(opposite(direction)) | OPEN(turned(direction, (enum turn)(way % 3)))) == sides) {
            pipe->direction = direction;
            plumbing_lay(plumbing, pipe, (enum turn)(way % 3));
            return;
        }
    }
    check_case("there is no piece with the sides %u", sides);
    CHECK(false);
}

void test_join(void)
{
    for (int join = 0; join < 2; ++join) {
        struct plumbing_rules rules = usual;
        rules.join = join == 1;
        for (int old = 0; old < PIECES; ++old) {
            for (int new = 0; new < PIECES; ++new) {
                struct plumbing plumbing;
                begin(&plumbing, &rules, 1, 1, 1);
                lay_shape(&plumbing, shapes[old].sides);
                ink colour = plumbing.pipes[0].ink;
                lay_shape(&plumbing, shapes[new].sides);
                CHECK(plumbing.picture.cells[0].ink == colour);
                CHECK_NUMBER(plumbing.covered, 1);
                for (int style = STYLE_HEAVY; style <= STYLE_ASCII; ++style) {
                    unsigned both = join == 1 ? shapes[old].sides | shapes[new].sides : shapes[new].sides;
                    char expected[8];
                    check_case("join %d, style %d: %s and then %s", join, style,
                               shapes[old].glyphs[style], shapes[new].glyphs[style]);
                    (void)snprintf(expected, sizeof expected, "%s\n", glyph_of(both, (enum style)style));
                    CHECK_TEXT(text_of(&plumbing.picture, (enum style)style), expected);
                }
                plumbing_free(&plumbing);
            }
        }
    }

    /* Named examples. */
    static const struct {
        int old, new;
        const char *result;
    } examples[] = { { 0, 3, "┳\n" }, { 2, 5, "╋\n" }, { 1, 1, "┃\n" } };
    struct plumbing_rules rules = usual;
    rules.join = true;
    for (int i = 0; i < 3; ++i) {
        struct plumbing plumbing;
        begin(&plumbing, &rules, 1, 1, 1);
        lay_shape(&plumbing, shapes[examples[i].old].sides);
        lay_shape(&plumbing, shapes[examples[i].new].sides);
        CHECK_TEXT(text_of(&plumbing.picture, STYLE_HEAVY), examples[i].result);
        plumbing_free(&plumbing);
    }
}

void test_fill(void)
{
    struct plumbing_rules rules = usual;
    struct plumbing plumbing;
    int full = 0;

    /* 50 percent of 15 places are reached by 8. */
    rules.fill = 50;
    begin(&plumbing, &rules, 9, 5, 3);
    for (int i = 0; i < 5000; ++i) {
        bool was_full = plumbing_full(&plumbing);
        size_t before = plumbing.covered;
        plumbing_step(&plumbing);
        CHECK(plumbing.covered <= 8);
        CHECK(plumbing_full(&plumbing) == (plumbing.covered == 8));
        if (was_full) {
            CHECK_NUMBER(plumbing.covered, 1);
            ++full;
        } else {
            CHECK(plumbing.covered == before || plumbing.covered == before + 1);
        }
    }
    CHECK(full > 100);
    plumbing_free(&plumbing);

    /* With 100, nothing ends a round, not even a window without a free place. */
    rules.fill = 100;
    begin(&plumbing, &rules, 9, 5, 3);
    for (int i = 0; i < 5000; ++i) {
        size_t before = plumbing.covered;
        plumbing_step(&plumbing);
        CHECK(plumbing.covered >= before && !plumbing_full(&plumbing));
    }
    CHECK_NUMBER(plumbing.covered, 15);
    CHECK_NUMBER(plumbing.rounds, 1);
    plumbing_free(&plumbing);

    /* A single piece is more than 99 percent of the smallest window. */
    rules.fill = 99;
    begin(&plumbing, &rules, 9, 1, 1);
    for (int i = 0; i < 10; ++i) {
        plumbing_step(&plumbing);
        CHECK(plumbing_full(&plumbing));
        CHECK_NUMBER(plumbing.rounds, i + 1);
    }
    plumbing_free(&plumbing);
}

static int channel(ink colour, int shift)
{
    return (int)(colour >> shift & 255);
}

void test_colours(void)
{
    static const int variances[] = { 0, 50, 255 };
    struct plumbing plumbing;

    for (int i = 0; i < 3; ++i) {
        struct plumbing_rules rules = usual;
        int least[3] = { 255, 255, 255 }, most[3] = { 0, 0, 0 };
        int variance = variances[i];

        rules.colour = (struct colour){ 255, 0, 0 };
        rules.variance = variance;
        rules.turn = 0;
        begin(&plumbing, &rules, 2, 1, 1); /* every piece passes an edge */
        for (int k = 0; k < 20000; ++k) {
            plumbing_step(&plumbing);
            for (int c = 0; c < 3; ++c) {
                int value = channel(plumbing.picture.cells[0].ink, 16 - 8 * c);
                least[c] = value < least[c] ? value : least[c];
                most[c] = value > most[c] ? value : most[c];
            }
        }
        check_case("variance %d", variance);
        CHECK_NUMBER(least[0], 255 - variance);
        CHECK_NUMBER(most[0], 255);
        CHECK_NUMBER(least[1], 0);
        CHECK_NUMBER(most[1], variance);
        CHECK_NUMBER(least[2], 0);
        CHECK_NUMBER(most[2], variance);
        plumbing_free(&plumbing);
    }

    /* Random hues: a new one after each passage, and never one near to grey. */
    check_case("%s", "random hues");
    struct plumbing_rules rules = usual;
    int changes = 0;
    rules.any_hue = true;
    rules.variance = 0;
    begin(&plumbing, &rules, 2, 1, 1);
    for (int k = 0; k < 1000; ++k) {
        ink before = plumbing.pipes[0].ink;
        plumbing_step(&plumbing);
        changes += plumbing.pipes[0].ink != before;
    }
    CHECK(changes > 980);
    plumbing_free(&plumbing);

    check_case("%s", "without a palette");
    rules.palette = PALETTE_NONE;
    begin(&plumbing, &rules, 2, 9, 9);
    for (int k = 0; k < 1000; ++k)
        plumbing_step(&plumbing);
    for (size_t i = 0; i < picture_places(&plumbing.picture); ++i)
        CHECK_NUMBER(plumbing.picture.cells[i].ink, 0);
    plumbing_free(&plumbing);
}

/* What a round looks like depends on its number, not on the length of the ones
 * before it. */
void test_rounds(void)
{
    struct plumbing_rules rules = usual;
    struct plumbing a, b;

    rules.pipes = 5;
    begin(&a, &rules, 6, 30, 10);
    begin(&b, &rules, 6, 80, 24);
    for (int i = 0; i < 100; ++i)
        plumbing_step(&a);
    plumbing_again(&a);
    plumbing_step(&b);
    CHECK(plumbing_resize(&b, 40, 30) && plumbing_resize(&b, 30, 10));
    for (int i = 0; i < 300; ++i) {
        plumbing_step(&a);
        plumbing_step(&b);
        check_case("picture %d", i);
        CHECK(same_picture(&a.picture, &b.picture));
    }
    check_case("%s", "");
    CHECK(a.rounds == 2 && b.rounds == 2);
    plumbing_again(&a);
    plumbing_step(&a);
    CHECK(!same_picture(&a.picture, &b.picture));
    plumbing_free(&a);
    plumbing_free(&b);
}

/* Reads a command line with one option. */
static enum options_result read_one(const char *option, const char *value, struct options *options,
                                    struct problem *problem)
{
    static char joined[300]; /* the options can point into it */
    char name[] = "pipes";
    char *values[3] = { name, joined, NULL };

    problem->text[0] = '\0';
    (void)snprintf(joined, sizeof joined, "%s%s%s", option, value != NULL ? "=" : "", value != NULL ? value : "");
    return options_read(options, 2, values, problem);
}

static void good_option(const char *option, const char *value, struct options *options)
{
    struct problem problem;
    check_case("%s=%s", option, value != NULL ? value : "");
    CHECK_NUMBER(read_one(option, value, options, &problem), OPTIONS_RUN);
    CHECK_TEXT(problem.text, "");
}

static void wrong_option(const char *option, const char *value, const char *what, const char *allowed)
{
    struct options options;
    struct problem problem;
    char message[400];

    check_case("%s=%s", option, value);
    CHECK_NUMBER(read_one(option, value, &options, &problem), OPTIONS_WRONG);
    (void)snprintf(message, sizeof message, "%s: %s %s (%s)", option,
                   value[0] != '\0' ? value : "an empty value", what, allowed);
    CHECK_TEXT(problem.text, message);
}

#define NO_NUMBER "is not a number"
#define NOT_WHOLE "is not a whole number"

/* Limits and wrong values of an option that takes a whole number. */
static void check_whole(const char *option, const char *allowed, const char *too_small, const char *too_large)
{
    static const char *const wrong[] = { "", "5x", "1e3", "-5", "+5", "nan", " 5", "2.5" };

    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; ++i)
        wrong_option(option, wrong[i], NOT_WHOLE, allowed);
    if (too_small != NULL)
        wrong_option(option, too_small, "is too small", allowed);
    wrong_option(option, too_large, "is too large", allowed);
    wrong_option(option, "18446744073709551617", "is too large", allowed);
}

static bool same_colour(struct colour colour, int red, int green, int blue)
{
    return colour.red == red && colour.green == green && colour.blue == blue;
}

void test_options(void)
{
    struct options o;
    struct problem problem;
    char name[] = "pipes";

    char *nothing[] = { name, NULL };
    CHECK_NUMBER(options_read(&o, 1, nothing, &problem), OPTIONS_RUN);
    CHECK_NUMBER(o.player.delay, 15);
    CHECK(o.player.frames == 0 && o.player.time == 0 && !o.player.any_key && !o.player.bold);
    CHECK(o.plumbing.pipes == 1 && o.plumbing.turn == 20 * NUMBER_ONE && o.plumbing.fill == 70);
    CHECK(!o.plumbing.join && !o.plumbing.any_hue && o.plumbing.variance == 25 && o.warmup == 0);
    CHECK(same_colour(o.plumbing.colour, 0x99, 0x19, 0x99));
    CHECK(!o.style_given && !o.palette_given && !o.seed_given && o.print_rows == 0);

    good_option("--delay", "1", &o);
    CHECK_NUMBER(o.player.delay, 1);
    good_option("--delay", "10000", &o);
    CHECK_NUMBER(o.player.delay, 10000);
    check_whole("--delay", "1 to 10000", "0", "10001");
    CHECK_NUMBER(read_one("--delay", "\x01\n", &o, &problem), OPTIONS_WRONG);
    CHECK_TEXT(problem.text, "--delay: a value without visible characters is not a whole number (1 to 10000)");

    good_option("--pipes", "1", &o);
    CHECK_NUMBER(o.plumbing.pipes, 1);
    good_option("--pipes", "1000", &o);
    CHECK_NUMBER(o.plumbing.pipes, 1000);
    check_whole("--pipes", "1 to 1000", "0", "1001");

    good_option("--turn", "0", &o);
    CHECK(o.plumbing.turn == 0);
    good_option("--turn", "100", &o);
    CHECK(o.plumbing.turn == PLUMBING_ALWAYS);
    good_option("--turn", "0.25", &o);
    CHECK(o.plumbing.turn == NUMBER_ONE / 4);
    wrong_option("--turn", "120", "is too large", "0 to 100");
    wrong_option("--turn", "100.01", "is too large", "0 to 100");
    wrong_option("--turn", "-1", NO_NUMBER, "0 to 100");
    wrong_option("--turn", "nan", NO_NUMBER, "0 to 100");
    wrong_option("--turn", "", NO_NUMBER, "0 to 100");
    wrong_option("--turn", "1e1", NO_NUMBER, "0 to 100");

    good_option("--fill", "1", &o);
    CHECK_NUMBER(o.plumbing.fill, 1);
    good_option("--fill", "100", &o);
    CHECK_NUMBER(o.plumbing.fill, 100);
    check_whole("--fill", "1 to 100", "0", "101");

    good_option("--warmup", "0", &o);
    CHECK_NUMBER(o.warmup, 0);
    good_option("--warmup", "1000000", &o);
    CHECK_NUMBER(o.warmup, 1000000);
    check_whole("--warmup", "0 to 1000000", NULL, "1000001");

    good_option("--cross", "join", &o);
    CHECK(o.plumbing.join);
    good_option("--cross", "over", &o);
    CHECK(!o.plumbing.join);
    wrong_option("--cross", "", "is unknown", "over or join");
    wrong_option("--cross", "under", "is unknown", "over or join");

    static const char *const names[] = { "heavy", "light", "round", "double", "ascii" };
    static const char styles[] = "auto, heavy, light, round, double or ascii";
    for (int i = 0; i < 5; ++i) {
        good_option("--style", names[i], &o);
        CHECK(o.style_given);
        CHECK_NUMBER(o.style, i);
    }
    good_option("--style", "auto", &o);
    CHECK(!o.style_given);
    wrong_option("--style", "", "is unknown", styles);
    wrong_option("--style", "thin", "is unknown", styles);

    static const char colours[] =
        "random, black, red, green, yellow, blue, magenta, cyan, white or six hexadecimal digits";
    good_option("--color", "000000", &o);
    CHECK(same_colour(o.plumbing.colour, 0, 0, 0));
    good_option("--color", "FFffFF", &o);
    CHECK(same_colour(o.plumbing.colour, 255, 255, 255));
    good_option("--color", "red", &o);
    CHECK(same_colour(o.plumbing.colour, 0x99, 0x19, 0x19) && !o.plumbing.any_hue);
    good_option("--color", "random", &o);
    CHECK(o.plumbing.any_hue);
    wrong_option("--color", "", "is not a colour", colours);
    wrong_option("--color", "pink", "is not a colour", colours);
    wrong_option("--color", "#00ff00", "is not a colour", colours);

    good_option("--variance", "0", &o);
    CHECK_NUMBER(o.plumbing.variance, 0);
    good_option("--variance", "255", &o);
    CHECK_NUMBER(o.plumbing.variance, 255);
    check_whole("--variance", "0 to 255", NULL, "256");

    good_option("--bold", NULL, &o);
    CHECK(o.player.bold);
    good_option("--no-bold", NULL, &o);
    CHECK(!o.player.bold);

    static const char modes[] = "auto, 24bit, 256, 16 or none";
    static const char *const palettes[] = { "none", "16", "256", "24bit" };
    for (int i = 0; i < 4; ++i) {
        good_option("--colors", palettes[i], &o);
        CHECK(o.palette_given);
        CHECK_NUMBER(o.palette, i);
    }
    good_option("--colors", "auto", &o);
    CHECK(!o.palette_given);
    wrong_option("--colors", "8", "is unknown", modes);
    wrong_option("--colors", "", "is unknown", modes);

    static const char seconds[] = "above 0, up to 1000000000";
    good_option("--time", "0.000000001", &o);
    CHECK_NUMBER(o.player.time, 1);
    good_option("--time", "2.5", &o);
    CHECK_NUMBER(o.player.time, 2500000000);
    good_option("--time", "1000000000", &o);
    CHECK_NUMBER(o.player.time, 1000000000 * (long long)NUMBER_ONE);
    wrong_option("--time", "0", "is too small", seconds);
    wrong_option("--time", "1000000000.1", "is too large", seconds);
    wrong_option("--time", "-1", NO_NUMBER, seconds);
    wrong_option("--time", "", NO_NUMBER, seconds);
    wrong_option("--time", "inf", NO_NUMBER, seconds);

    good_option("--frames", "1", &o);
    CHECK(o.player.frames == 1);
    good_option("--frames", "18446744073709551615", &o);
    CHECK(o.player.frames == UINT64_MAX);
    check_whole("--frames", "1 to 18446744073709551615", "0", "18446744073709551616");
    good_option("--seed", "0", &o);
    CHECK(o.seed_given && o.seed == 0);
    good_option("--seed", "18446744073709551615", &o);
    CHECK(o.seed_given && o.seed == UINT64_MAX);
    check_whole("--seed", "0 to 18446744073709551615", NULL, "18446744073709551616");

    good_option("--any-key", NULL, &o);
    CHECK(o.player.any_key);

    static const char size[] = "COLUMNSxROWS, 1x1 to 1000x1000";
    static const char *const no_size[] = { "", "80", "80x", "x24", "0x24", "80x0", "1001x1", "1x1001",
                                           "80x24x1", "80X24", "-1x5", "80 x 24", "000000000000000000000000000001x1" };
    good_option("--print", "1x1", &o);
    CHECK(o.print_columns == 1 && o.print_rows == 1);
    good_option("--print", "1000x1000", &o);
    CHECK(o.print_columns == 1000 && o.print_rows == 1000);
    for (size_t i = 0; i < sizeof no_size / sizeof no_size[0]; ++i)
        wrong_option("--print", no_size[i], "is not a size", size);

    check_case("%s", "several options");
    char *many[] = { name, "-Bbd5", "-p", "3", "-T7.5", "-d", "6", "-xjoin", "-Sround", "-f", "9", "-w4", NULL };
    CHECK_NUMBER(options_read(&o, 12, many, &problem), OPTIONS_RUN);
    CHECK(o.player.delay == 6 && o.player.bold && o.plumbing.pipes == 3 && o.plumbing.join);
    CHECK(o.plumbing.turn == 7 * NUMBER_ONE + NUMBER_ONE / 2 && o.style == STYLE_ROUND);
    CHECK(o.plumbing.fill == 9 && o.warmup == 4);
    CHECK_NUMBER(read_one("--help", NULL, &o, &problem), OPTIONS_HELP);
    CHECK_NUMBER(read_one("-h", NULL, &o, &problem), OPTIONS_HELP);
    CHECK_NUMBER(read_one("--version", NULL, &o, &problem), OPTIONS_VERSION);
}

void test_help(void)
{
    static const char *const words[] = {
        "-d, --delay", "-p, --pipes", "-T, --turn", "-f, --fill", "-w, --warmup", "-x, --cross",
        "-S, --style", "-c, --color", "-v, --variance", "-b, --bold", "-B, --no-bold", "--colors",
        "-t, --time", "-n, --frames", "-s, --seed", "--any-key", "--print", "-h, --help", "--version",
        /* limits and defaults */
        "(1 to 10000) [15]", "(1 to 1000) [1]", "(0 to 100) [20]", "(0 to 1000000) [0]", "[70]",
        "(0 to 255) [25]", "[991999", "0 to 18446744073709551615", "1x1 to 1000x1000",
        "q, Escape or Ctrl-C",
    };
    int column = 0, widest = 0;

    for (size_t i = 0; i < sizeof words / sizeof words[0]; ++i) {
        check_case("\"%s\" in the help", words[i]);
        CHECK(strstr(options_help, words[i]) != NULL);
    }
    for (const char *c = options_help; *c != '\0'; ++c) {
        CHECK(*c == '\n' || (*c >= ' ' && *c <= '~'));
        column = *c == '\n' ? 0 : column + 1;
        widest = column > widest ? column : widest;
    }
    check_case("%s", "");
    CHECK(widest <= 80);
}

/* 120 x 40, usual settings: less than 5 kB in one second of 67 pictures. */
void test_output_rate(void)
{
    struct painter painter = { .glyphs = style_glyphs(STYLE_HEAVY) };
    struct plumbing plumbing;
    struct text text = { 0 };
    size_t largest = 0, second = 0;

    begin(&plumbing, &usual, 21, 120, 40);
    CHECK(painter_clear(&painter, 120, 40, &text));
    for (int i = 1; i <= 67 * 300; ++i) {
        plumbing_step(&plumbing);
        painter_paint(&painter, &plumbing.picture, &text);
        second += text.size;
        text_clear(&text);
        if (i % 67 == 0) {
            largest = second > largest ? second : largest;
            second = 0;
        }
    }
    check_case("%d bytes in the busiest second", (int)largest);
    CHECK(largest < 5000 && largest > 500);
    text_free(&text);
    plumbing_free(&plumbing);
    painter_free(&painter);
}
