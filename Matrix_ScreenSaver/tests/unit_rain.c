/* Tests of the rain, the characters and the command line. */
#include "unit.h"

#include "check.h"
#include "compare.h"

#include "characters.h"
#include "number.h"
#include "options.h"
#include "painter.h"
#include "rain.h"

#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* So many different characters that two equal ones are the same one. */
#define MANY_GLYPHS 1000000000

static const struct rain_rules usual = {
    .shortest = 5, .longest = 25, .gap = 10, .rate = 7 * NUMBER_ONE, .glyphs = 94,
    .colour = { 0x19, 0x99, 0x19 }, .variance = 25, .palette = PALETTE_24BIT,
};

static void draw(const struct rain *rain, struct picture *picture, int columns, int rows)
{
    if (picture->columns != columns || picture->rows != rows)
        if (!picture_resize(picture, columns, rows))
            abort();
    rain_draw(rain, picture);
}

static void step(struct rain *rain)
{
    if (!rain_step(rain))
        abort();
}

static void begin(struct rain *rain, const struct rain_rules *rules, uint64_t seed, int columns, int rows)
{
    rain_start(rain, rules, seed);
    if (!rain_cover(rain, columns, rows))
        abort();
}

/* One column, 6 rows, length 2, gap 2, rate 100. The digit is the number of the
 * picture in which the character came. */
void test_rain_example(void)
{
    static const char *const expected[6] = {
        "00..44..8",
        ".11..55..",
        "..22..66.",
        "...33..77",
        "....44..8",
        ".....55..",
    };
    struct rain_rules rules = usual;
    struct picture picture = { 0 };
    struct rain rain;
    uint32_t came[6][10] = { { 0 } };

    rules.shortest = rules.longest = rules.gap = 2;
    rules.rate = RAIN_ALWAYS;
    rules.glyphs = MANY_GLYPHS;
    begin(&rain, &rules, 11, 1, 6);
    for (int i = 0; i < 9; ++i) {
        step(&rain);
        draw(&rain, &picture, 1, 6);
        for (int row = 0; row < 6; ++row) {
            uint32_t glyph = picture_at(&picture, 0, row)->glyph;
            char mark = expected[row][i];
            check_case("picture %d, row %d", i, row + 1);
            if (mark == '.') {
                CHECK_NUMBER(glyph, 0);
                continue;
            }
            CHECK(glyph != 0);
            if (mark - '0' == i)
                came[row][i] = glyph;
            CHECK_NUMBER(glyph, came[row][mark - '0']);
            for (int other = 0; other < i; ++other)
                CHECK(other == mark - '0' || came[row][other] != glyph);
        }
    }
    rain_free(&rain);
    picture_free(&picture);
}

/*
 * The observer looks at nothing but the pictures. It finds the lines in them by
 * the colour of the head, follows each line from picture to picture, and checks
 * the rules of the rain.
 */
struct line {
    int head;    /* row, also below the window */
    int length;  /* 0 as long as the upper end has not appeared */
};

struct observer {
    struct rain_rules rules;
    ink head, body, tail;
    int rows;
    struct line *lines; /* of one column, lowest first */
    int count;
    int *shortest_seen;
    long starts;
};

static int top_of(const struct line *line)
{
    return line->length == 0 ? 0 : line->head - line->length + 1;
}

/* Advances one line by a row and checks what the new picture shows of it. */
static bool follow(struct observer *observer, struct line *line, const struct picture *before,
                   const struct picture *after, int column)
{
    int rows = observer->rows;
    int old_top = top_of(line) < 0 ? 0 : top_of(line);
    int old_head = line->head;

    ++line->head;
    if (line->length == 0) {
        /* The end appears when the first row is empty again, or when it holds
         * the head of the next line. */
        const struct cell *first = picture_at(after, column, 0);
        if (first->glyph == 0 || first->ink == observer->head) {
            line->length = line->head;
            CHECK(line->length >= observer->rules.shortest && line->length <= observer->rules.longest);
        } else {
            CHECK(line->head < observer->rules.longest);
        }
    }
    for (int row = top_of(line); row <= line->head && row < rows; ++row) {
        const struct cell *cell = picture_at(after, column, row);
        int behind = line->head - row;
        if (!CHECK(cell->glyph != 0))
            return false;
        if (row >= old_top && row <= old_head)
            CHECK_NUMBER(cell->glyph, picture_at(before, column, row)->glyph);
        if (behind == 0)
            CHECK_NUMBER(cell->ink, observer->head);
        else if (line->length != 0)
            CHECK_NUMBER(cell->ink, 3 * behind >= 2 * line->length ? observer->tail : observer->body);
        else
            CHECK(cell->ink == observer->body || cell->ink == observer->tail);
    }
    return true;
}

static void observe_column(struct observer *observer, const struct picture *before,
                           const struct picture *after, int column)
{
    int covered = 0, shown = 0;

    for (int i = 0; i < observer->count; ++i)
        if (!follow(observer, &observer->lines[i], before, after, column))
            return;

    /* A line whose end has left the window is over, but the distance to the next
     * one counts on below the window. So the newest one is always kept. */
    int gone = 0;
    while (gone < observer->count - 1 && observer->lines[gone].length != 0
           && top_of(&observer->lines[gone]) >= observer->rows)
        ++gone;
    memmove(observer->lines, observer->lines + gone, (size_t)(observer->count - gone) * sizeof *observer->lines);
    observer->count -= gone;

    const struct cell *first = picture_at(after, column, 0);
    if (first->ink == observer->head) {
        if (observer->count > 0) {
            const struct line *previous = &observer->lines[observer->count - 1];
            int free_rows = top_of(previous) - 1;
            CHECK(previous->length != 0);
            CHECK(free_rows >= observer->rules.gap);
            if (observer->rules.rate == RAIN_ALWAYS)
                CHECK_NUMBER(free_rows, observer->rules.gap);
        }
        observer->lines[observer->count++] = (struct line){ .head = 0 };
        ++observer->starts;
        if (observer->rules.longest == 1)
            observer->lines[observer->count - 1].length = 1;
    }

    /* Nothing but these lines is in the column, and no two of them share a row. */
    for (int i = 0; i < observer->count; ++i) {
        int top = top_of(&observer->lines[i]) < 0 ? 0 : top_of(&observer->lines[i]);
        int last = observer->lines[i].head < observer->rows ? observer->lines[i].head : observer->rows - 1;
        if (i > 0)
            CHECK(observer->lines[i].head < top_of(&observer->lines[i - 1]));
        covered += last >= top ? last - top + 1 : 0;
    }
    for (int row = 0; row < observer->rows; ++row) {
        const struct cell *cell = picture_at(after, column, row);
        shown += cell->glyph != 0;
        CHECK(cell->glyph != 0 || cell->ink == 0);
    }
    CHECK_NUMBER(shown, covered);
}

static long observe(const struct rain_rules *rules, uint64_t seed, int columns, int rows, int pictures)
{
    struct observer observer = { .rules = *rules, .rows = rows };
    struct picture before = { 0 }, after = { 0 };
    struct line *lines = calloc((size_t)columns * (size_t)(rows + 2), sizeof *lines);
    int *counts = calloc((size_t)columns, sizeof *counts);
    struct rain rain;
    struct rain_rules one_colour = *rules;

    if (lines == NULL || counts == NULL)
        abort();
    /* The colours that lines with the basic colour have in every rain. */
    observer.head = colour_ink((struct colour){ 175, 223, 175 }, PALETTE_24BIT);
    observer.body = colour_ink((struct colour){ 0x19, 0x99, 0x19 }, PALETTE_24BIT);
    observer.tail = colour_ink((struct colour){ 0, 80, 0 }, PALETTE_24BIT);
    one_colour.variance = 0;
    one_colour.glyphs = MANY_GLYPHS;
    begin(&rain, &one_colour, seed, columns, rows);
    draw(&rain, &after, columns, rows);

    for (int i = 0; i < pictures; ++i) {
        copy_picture(&before, &after);
        step(&rain);
        draw(&rain, &after, columns, rows);
        for (int column = 0; column < columns; ++column) {
            observer.lines = lines + (size_t)column * (size_t)(rows + 2);
            observer.count = counts[column];
            observe_column(&observer, &before, &after, column);
            counts[column] = observer.count;
        }
    }
    rain_free(&rain);
    picture_free(&before);
    picture_free(&after);
    free(lines);
    free(counts);
    return observer.starts;
}

void test_rain_rules(void)
{
    struct random random = random_start(2024);
    long starts = 0;

    for (int i = 0; i < 240; ++i) {
        struct rain_rules rules = usual;
        int columns = random_between(&random, 1, 12), rows = random_between(&random, 1, 40);
        uint64_t seed = random_next(&random);
        int longest = i % 6 == 0 ? 1000 : 40;

        rules.shortest = random_between(&random, 1, i % 5 == 0 ? 1 : 30);
        rules.longest = random_between(&random, rules.shortest, longest);
        rules.gap = i % 4 == 0 ? 0 : random_between(&random, 0, 30);
        rules.rate = i % 3 == 0 ? RAIN_ALWAYS : NUMBER_ONE / 10 + random_below(&random, RAIN_ALWAYS);
        if (rules.rate > RAIN_ALWAYS)
            rules.rate = RAIN_ALWAYS;
        check_case("combination %d: %dx%d, length %d-%d, gap %d", i, columns, rows, rules.shortest,
                   rules.longest, rules.gap);
        starts += observe(&rules, seed, columns, rows, 300);
    }
    check_case("%s", "");
    CHECK(starts > 10000); /* the observer has really seen something */

    check_case("%s", "the largest settings");
    struct rain_rules rules = usual;
    rules.shortest = 1;
    rules.longest = 1000;
    rules.gap = 0;
    rules.rate = RAIN_ALWAYS;
    observe(&rules, 1, 100, 100, 1200);
    rules.longest = 1;
    observe(&rules, 1, 50, 200, 400);
    rules.gap = 1000;
    observe(&rules, 1, 20, 5, 3000);
}

/* Counts the lengths of the lines that start, until there are enough. */
static void count_lengths(int shortest, int longest, uint64_t rate, int wanted, int *counts)
{
    struct rain_rules rules = usual;
    struct rain rain;
    int count = 0;

    rules.shortest = shortest;
    rules.longest = longest;
    rules.rate = rate;
    begin(&rain, &rules, 99, 500, 24);
    while (count < wanted) {
        step(&rain);
        for (int i = 0; i < rain.columns && count < wanted; ++i) {
            const struct column *column = &rain.column[i];
            if (column->count == 0)
                continue;
            const struct drop *newest = &column->drops[(column->oldest + column->count - 1) % column->room];
            if (newest->start != rain.pictures - 1)
                continue;
            CHECK(newest->length >= shortest && newest->length <= longest);
            ++counts[newest->length];
            ++count;
        }
    }
    rain_free(&rain);
}

void test_rain_lengths(void)
{
    static const uint64_t rates[] = { 1 * NUMBER_ONE, 7 * NUMBER_ONE, RAIN_ALWAYS };

    for (int i = 0; i < 3; ++i) {
        int counts[26] = { 0 };
        double sum = 0, expected = 10000 / 21.0;

        check_case("rate %d", (int)(rates[i] / NUMBER_ONE));
        count_lengths(5, 25, rates[i], 10000, counts);
        for (int length = 5; length <= 25; ++length) {
            CHECK(counts[length] > 0);
            sum += (counts[length] - expected) * (counts[length] - expected) / expected;
        }
        /* 20 degrees of freedom: 45.3 is exceeded once in 1000. */
        CHECK(sum < 45.3);

        int equal[26] = { 0 };
        count_lengths(7, 7, rates[i], 10000, equal);
        CHECK_NUMBER(equal[7], 10000);
    }
}

void test_rain_rate(void)
{
    static const uint64_t rates[] = { NUMBER_ONE / 10, 7 * NUMBER_ONE, 50 * NUMBER_ONE, RAIN_ALWAYS };

    for (int i = 0; i < 4; ++i) {
        struct rain_rules rules = usual;
        struct rain rain;
        long chances = 0, starts = 0;

        rules.rate = rates[i];
        rules.shortest = rules.longest = 1;
        rules.gap = 0;
        begin(&rain, &rules, 4, 400, 1);
        for (int k = 0; k < 1000; ++k) {
            for (int c = 0; c < rain.columns; ++c)
                chances += rain.column[c].open <= rain.pictures;
            step(&rain);
            for (int c = 0; c < rain.columns; ++c)
                starts += rain.column[c].count != 0;
        }
        double part = (double)rates[i] / (double)RAIN_ALWAYS;
        double expected = (double)chances * part, variance = expected * (1 - part);
        double difference = (double)starts - expected;
        check_case("rate %g: %ld of %ld", part, starts, chances);
        CHECK(difference * difference <= 16 * variance); /* four standard deviations */
        rain_free(&rain);
    }
}

void test_rain_begin(void)
{
    struct rain_rules rules = usual;
    struct rain rain;
    int started = 0;

    /* 3 seconds with the usual 20 pictures per second */
    begin(&rain, &rules, 8, 300, 24);
    bool *seen = calloc((size_t)rain.columns, sizeof *seen);
    if (seen == NULL)
        abort();
    for (int i = 0; i < 60; ++i) {
        step(&rain);
        for (int c = 0; c < rain.columns; ++c)
            seen[c] = seen[c] || rain.column[c].count != 0;
    }
    for (int c = 0; c < rain.columns; ++c)
        started += seen[c];
    CHECK(started > rain.columns / 3);
    free(seen);
    rain_free(&rain);

    /* Even at the highest rate the columns do not begin all together. */
    rules.rate = RAIN_ALWAYS;
    begin(&rain, &rules, 8, 300, 24);
    for (int i = 0; i < 25; ++i) {
        step(&rain);
        started = 0;
        for (int c = 0; c < rain.columns; ++c)
            started += rain.column[c].count != 0 && rain.column[c].drops[0].start == rain.pictures - 1;
        check_case("picture %d", i);
        CHECK(started > 0 && started < 40);
    }
    rain_free(&rain);
}

/* The first rows and columns of `large` are `small`. */
static bool is_corner(const struct picture *small, const struct picture *large, int columns)
{
    for (int row = 0; row < small->rows; ++row)
        if (memcmp(picture_at(small, 0, row), picture_at(large, 0, row),
                   (size_t)columns * sizeof(struct cell)) != 0)
            return false;
    return true;
}

void test_rain_window(void)
{
    struct rain small, large, changing;
    struct picture a = { 0 }, b = { 0 };

    begin(&small, &usual, 12, 30, 10);
    begin(&large, &usual, 12, 200, 60);
    for (int i = 0; i < 200; ++i) {
        step(&small);
        step(&large);
        draw(&small, &a, 30, 10);
        draw(&large, &b, 200, 60);
        check_case("picture %d", i);
        CHECK(is_corner(&a, &b, 30));
    }
    rain_free(&small);

    /* A window that shrinks and grows again shows the same rain as before; in
     * columns that were never there before, the usual lines begin. */
    rain_free(&large);
    begin(&large, &usual, 12, 200, 60);
    begin(&changing, &usual, 12, 120, 60);
    for (int i = 0; i < 400; ++i) {
        int columns = i < 100 ? 120 : i < 200 ? 40 : i < 210 ? 1 : 200;
        int rows = i < 100 ? 60 : i < 200 ? 10 : i < 210 ? 1 : 60;
        CHECK(rain_cover(&changing, columns, rows));
        step(&changing);
        step(&large);
        draw(&changing, &a, columns, rows);
        draw(&large, &b, 200, 60);
        check_case("picture %d", i);
        CHECK(is_corner(&a, &b, columns < 120 ? columns : 120));
    }
    int filled = 0;
    for (int column = 120; column < 200; ++column)
        for (int row = 0; row < 60; ++row)
            if (picture_at(&a, column, row)->glyph != 0) {
                ++filled;
                break;
            }
    check_case("%s", "");
    CHECK(filled > 50);
    rain_free(&large);
    rain_free(&changing);
    picture_free(&a);
    picture_free(&b);
}

/* The lines of a column are stored from the oldest to the newest, and not longer
 * than they are visible, also when the window grows. */
void test_rain_store(void)
{
    static const int heights[] = { 3, 5, 50, 200 };
    struct rain_rules rules = usual;
    struct rain rain;

    rules.shortest = rules.longest = 1;
    rules.gap = 0;
    rules.rate = RAIN_ALWAYS;
    begin(&rain, &rules, 5, 20, 1);
    for (int i = 0; i < 1000; ++i) {
        int height = heights[i / 250];
        CHECK(rain_cover(&rain, 20, height));
        step(&rain);
        check_case("picture %d", i);
        for (int k = 0; k < 20; ++k) {
            const struct column *column = &rain.column[k];
            for (uint32_t n = 1; n < column->count; ++n)
                CHECK(column->drops[(column->oldest + n - 1) % column->room].start
                      < column->drops[(column->oldest + n) % column->room].start);
            CHECK(column->count <= (uint32_t)height);
            CHECK(i % 250 < 230 || column->count == (uint32_t)height);
        }
    }
    rain_free(&rain);
}

/* However many lines there are, none is missing. */
void test_rain_wall(void)
{
    struct rain_rules rules = usual;
    struct rain rain;
    struct picture picture = { 0 };

    rules.shortest = 1;
    rules.longest = 3;
    rules.gap = 0;
    rules.rate = RAIN_ALWAYS;
    begin(&rain, &rules, 77, 300, 1000);
    for (int i = 0; i < 1025; ++i)
        step(&rain);
    draw(&rain, &picture, 300, 1000);
    size_t empty = 0;
    for (size_t i = 0; i < picture_places(&picture); ++i)
        empty += picture.cells[i].glyph == 0;
    CHECK_NUMBER(empty, 0);
    rain_free(&rain);
    picture_free(&picture);
}

static int channel(ink colour, int shift)
{
    return (int)(colour >> shift & 255);
}

void test_rain_colours(void)
{
    struct rain_rules rules = usual;
    struct rain rain;
    int least[3] = { 255, 255, 255 }, most[3] = { 0, 0, 0 };

    begin(&rain, &rules, 5, 2000, 10);
    for (int i = 0; i < 100; ++i)
        step(&rain);
    for (int c = 0; c < rain.columns; ++c) {
        for (uint32_t k = 0; k < rain.column[c].count; ++k) {
            const struct drop *drop = &rain.column[c].drops[(rain.column[c].oldest + k) % rain.column[c].room];
            for (int i = 0; i < 3; ++i) {
                int body = channel(drop->body, 16 - 8 * i);
                least[i] = body < least[i] ? body : least[i];
                most[i] = body > most[i] ? body : most[i];
                CHECK(channel(drop->head, 16 - 8 * i) > body);
                CHECK(channel(drop->tail, 16 - 8 * i) < body || body == 0);
            }
        }
    }
    /* red and blue 0 to 50, green 128 to 178 */
    CHECK_NUMBER(least[0], 0);
    CHECK_NUMBER(most[0], 50);
    CHECK_NUMBER(least[1], 128);
    CHECK_NUMBER(most[1], 178);
    CHECK_NUMBER(least[2], 0);
    CHECK_NUMBER(most[2], 50);
    rain_free(&rain);

    /* No palette leaves a line invisible or sends a colour without need. */
    for (int palette = PALETTE_NONE; palette <= PALETTE_24BIT; ++palette) {
        struct picture picture = { 0 };
        rules.palette = (enum palette)palette;
        begin(&rain, &rules, 5, 200, 50);
        for (int i = 0; i < 100; ++i)
            step(&rain);
        draw(&rain, &picture, 200, 50);
        for (size_t i = 0; i < picture_places(&picture); ++i) {
            struct cell cell = picture.cells[i];
            CHECK(palette != PALETTE_NONE || cell.ink == 0);
            CHECK(cell.glyph == 0 || palette == PALETTE_NONE
                  || cell.ink != colour_ink((struct colour){ 0, 0, 0 }, rules.palette));
        }
        rain_free(&rain);
        picture_free(&picture);
    }
}

static void own(const char *text, enum own_characters expected, const char *wrong_expected, uint32_t count)
{
    struct characters characters = { 0 };
    const char *wrong = NULL;

    check_case("characters \"%s\"", text);
    CHECK_NUMBER(characters_own(&characters, text, &wrong), expected);
    CHECK_TEXT(wrong == NULL ? "" : wrong, wrong_expected);
    CHECK_NUMBER(characters.count, count);
    characters_free(&characters);
}

void test_characters(void)
{
    static const struct {
        const char *name, *first, *last;
        uint32_t count;
    } sets[] = {
        { "ascii", "!", "~", 94 },
        { "digits", "0", "9", 10 },
        { "binary", "0", "1", 2 },
        { "katakana", "\xEF\xBD\xA6", "\xEF\xBE\x9D", 56 },
    };
    struct characters characters;
    enum character_set set;

    for (int i = 0; i < 4; ++i) {
        check_case("set %s", sets[i].name);
        CHECK(characters_name(sets[i].name, &set) && characters_make(&characters, set));
        CHECK_NUMBER(characters.count, sets[i].count);
        CHECK(characters.glyphs[0].size == 1 && characters.glyphs[0].bytes[0] == ' ');
        CHECK_TEXT(characters.glyphs[1].bytes, sets[i].first);
        CHECK_TEXT(characters.glyphs[characters.count].bytes, sets[i].last);
        characters_free(&characters);
    }
    CHECK(!characters_name("", &set) && !characters_name("ASCII", &set) && !characters_name("hex", &set));

    static const char bytes[] = "contains bytes that are no characters in this locale";
    own("ab", OWN_GOOD, "", 2);
    own("aab", OWN_GOOD, "", 3);
    own("\xC3\xA9\xE2\x94\x81\xF0\x9F\xA9\xB0" "x", OWN_WRONG, "contains a character that is two columns wide", 0);
    own("\xC3\xA9\xE2\x94\x81" "x", OWN_GOOD, "", 3);
    own("", OWN_WRONG, "contains no character", 0);
    own("a b", OWN_WRONG, "contains a space", 0);
    own("a\xC2\xA0", OWN_WRONG, "contains a space", 0);
    own("\xE3\x80\x80", OWN_WRONG, "contains a space", 0);
    own("a\tb", OWN_WRONG, "contains a space", 0);
    own("a\033", OWN_WRONG, "contains a control character", 0);
    own("\xC2\x9B", OWN_WRONG, "contains a control character", 0);
    own("e\xCC\x81", OWN_WRONG, "contains a character without a width of its own", 0);
    own("\xE4\xB8\xAD", OWN_WRONG, "contains a character that is two columns wide", 0);
    own("a\xFF", OWN_WRONG, bytes, 0);
    own("a\xC3", OWN_WRONG, bytes, 0);
    own("\xC0\xAF", OWN_WRONG, bytes, 0);
    CHECK(locale_is_utf8());

    /* In the locale C only ASCII is left. */
    CHECK(setlocale(LC_CTYPE, "C") != NULL);
    CHECK(!locale_is_utf8());
    own("ab", OWN_GOOD, "", 2);
    check_case("%s", "locale C");
    const char *wrong = NULL;
    CHECK_NUMBER(characters_own(&characters, "\xC3\xA9", &wrong), OWN_WRONG);
    CHECK(setlocale(LC_CTYPE, "C.UTF-8") != NULL || setlocale(LC_CTYPE, "en_US.UTF-8") != NULL);

    /* Each character has the same chance; one that is given twice, twice of it. */
    struct rain_rules rules = usual;
    struct rain rain;
    struct picture picture = { 0 };
    long counts[4] = { 0 }, total = 0;
    rules.glyphs = 3;
    begin(&rain, &rules, 6, 1000, 100);
    for (int i = 0; i < 150; ++i)
        step(&rain);
    draw(&rain, &picture, 1000, 100);
    for (size_t i = 0; i < picture_places(&picture); ++i)
        ++counts[picture.cells[i].glyph];
    total = counts[1] + counts[2] + counts[3];
    for (int i = 1; i <= 3; ++i) {
        double difference = (double)counts[i] - (double)total / 3;
        check_case("character %d: %ld of %ld", i, counts[i], total);
        CHECK(total > 20000 && difference * difference < 16 * (double)total * 2 / 9);
    }
    rain_free(&rain);
    picture_free(&picture);
}

/* Reads a command line with one option. */
static enum options_result read_one(const char *option, const char *value, struct options *options,
                                    struct problem *problem)
{
    static char joined[300]; /* the options can point into it */
    char name[] = "matrix";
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

static void wrong_option(const char *option, const char *value, const char *expected)
{
    struct options options;
    struct problem problem;
    char message[400];

    check_case("%s=%s", option, value);
    CHECK_NUMBER(read_one(option, value, &options, &problem), OPTIONS_WRONG);
    (void)snprintf(message, sizeof message, "%s: %s %s", option, value[0] != '\0' ? value : "an empty value",
                   expected);
    CHECK_TEXT(problem.text, message);
}

static bool same_colour(struct colour colour, int red, int green, int blue)
{
    return colour.red == red && colour.green == green && colour.blue == blue;
}

void test_options(void)
{
    struct options o;
    char name[] = "matrix";
    struct problem problem;

    char *nothing[] = { name, NULL };
    CHECK_NUMBER(options_read(&o, 1, nothing, &problem), OPTIONS_RUN);
    CHECK_NUMBER(o.player.delay, 50);
    CHECK(o.player.frames == 0 && o.player.time == 0 && !o.player.any_key && o.player.bold);
    CHECK(o.rain.shortest == 5 && o.rain.longest == 25 && o.rain.gap == 10 && o.rain.variance == 25);
    CHECK(o.rain.rate == 7 * NUMBER_ONE && same_colour(o.rain.colour, 0x19, 0x99, 0x19));
    CHECK(o.set == SET_ASCII && o.own_characters == NULL && !o.palette_given && !o.seed_given);
    CHECK(o.print_rows == 0);

    static const char delay[] = "(1 to 10000)";
    char text[200];
#define WRONG(option, value, what, allowed) \
    ((void)snprintf(text, sizeof text, "%s %s", what, allowed), wrong_option(option, value, text))
#define NO_NUMBER "is not a whole number"

    good_option("--delay", "1", &o);
    CHECK_NUMBER(o.player.delay, 1);
    good_option("--delay", "10000", &o);
    CHECK_NUMBER(o.player.delay, 10000);
    WRONG("--delay", "0", "is too small", delay);
    WRONG("--delay", "10001", "is too large", delay);
    WRONG("--delay", "", NO_NUMBER, delay);
    WRONG("--delay", "5x", NO_NUMBER, delay);
    WRONG("--delay", "1e3", NO_NUMBER, delay);
    WRONG("--delay", "-5", NO_NUMBER, delay);
    WRONG("--delay", "18446744073709551666", "is too large", delay);
    CHECK_NUMBER(read_one("--delay", "\x01\n", &o, &problem), OPTIONS_WRONG);
    CHECK_TEXT(problem.text, "--delay: a value without visible characters is not a whole number (1 to 10000)");

    static const char range[] = "(MIN-MAX or one number, smallest first, 1 to 1000)";
    static const char *const no_range[] = { "0", "0-5", "1001", "5-1001", "30-10", "", "-", "5-", "-5",
                                            "5-6-7", "a-b", "5 - 6", "5x", "00000000005", "+5" };
    good_option("--length", "1", &o);
    CHECK(o.rain.shortest == 1 && o.rain.longest == 1);
    good_option("--length", "1-1000", &o);
    CHECK(o.rain.shortest == 1 && o.rain.longest == 1000);
    good_option("--length", "7-7", &o);
    CHECK(o.rain.shortest == 7 && o.rain.longest == 7);
    good_option("--length", "1000", &o);
    CHECK(o.rain.shortest == 1000 && o.rain.longest == 1000);
    for (size_t i = 0; i < sizeof no_range / sizeof no_range[0]; ++i)
        WRONG("--length", no_range[i], "is not a range", range);

    good_option("--gap", "0", &o);
    CHECK_NUMBER(o.rain.gap, 0);
    good_option("--gap", "1000", &o);
    CHECK_NUMBER(o.rain.gap, 1000);
    WRONG("--gap", "1001", "is too large", "(0 to 1000)");
    WRONG("--gap", "-1", NO_NUMBER, "(0 to 1000)");
    WRONG("--gap", "", NO_NUMBER, "(0 to 1000)");
    WRONG("--gap", "ten", NO_NUMBER, "(0 to 1000)");

    good_option("--rate", "0.1", &o);
    CHECK(o.rain.rate == NUMBER_ONE / 10);
    good_option("--rate", "100", &o);
    CHECK(o.rain.rate == RAIN_ALWAYS);
    good_option("--rate", "12.5", &o);
    CHECK(o.rain.rate == 12 * NUMBER_ONE + NUMBER_ONE / 2);
    WRONG("--rate", "0", "is too small", "(0.1 to 100)");
    WRONG("--rate", "0.09", "is too small", "(0.1 to 100)");
    WRONG("--rate", "100.1", "is too large", "(0.1 to 100)");
    WRONG("--rate", "", "is not a number", "(0.1 to 100)");
    WRONG("--rate", "nan", "is not a number", "(0.1 to 100)");

    static const char colours[] = "(black, red, green, yellow, blue, magenta, cyan, white or six hexadecimal digits)";
    good_option("--color", "000000", &o);
    CHECK(same_colour(o.rain.colour, 0, 0, 0));
    good_option("--color", "FFffFF", &o);
    CHECK(same_colour(o.rain.colour, 255, 255, 255));
    good_option("--color", "red", &o);
    CHECK(same_colour(o.rain.colour, 0x99, 0x19, 0x19));
    WRONG("--color", "", "is not a colour", colours);
    WRONG("--color", "pink", "is not a colour", colours);
    WRONG("--color", "#00ff00", "is not a colour", colours);

    good_option("--variance", "0", &o);
    CHECK_NUMBER(o.rain.variance, 0);
    good_option("--variance", "255", &o);
    CHECK_NUMBER(o.rain.variance, 255);
    WRONG("--variance", "256", "is too large", "(0 to 255)");
    WRONG("--variance", "-1", NO_NUMBER, "(0 to 255)");
    WRONG("--variance", "", NO_NUMBER, "(0 to 255)");

    good_option("--no-bold", NULL, &o);
    CHECK(!o.player.bold);
    good_option("--bold", NULL, &o);
    CHECK(o.player.bold);

    static const char sets[] = "(ascii, digits, binary, katakana, or = followed by visible characters "
                               "that are one column wide)";
    good_option("--chars", "katakana", &o);
    CHECK_NUMBER(o.set, SET_KATAKANA);
    good_option("--chars", "==", &o);
    CHECK_TEXT(o.own_characters, "=");
    WRONG("--chars", "", "is unknown", sets);
    WRONG("--chars", "hex", "is unknown", sets);
    WRONG("--chars", "=", "contains no character", sets);
    WRONG("--chars", "=a b", "contains a space", sets);
    CHECK_NUMBER(read_one("--chars", "=\033", &o, &problem), OPTIONS_WRONG);
    CHECK(strchr(problem.text, '\033') == NULL && strstr(problem.text, "control character") != NULL);

    static const char modes[] = "(auto, 24bit, 256, 16 or none)";
    good_option("--colors", "auto", &o);
    CHECK(!o.palette_given);
    good_option("--colors", "none", &o);
    CHECK(o.palette_given && o.palette == PALETTE_NONE);
    good_option("--colors", "16", &o);
    CHECK(o.palette_given && o.palette == PALETTE_16);
    good_option("--colors", "256", &o);
    CHECK(o.palette_given && o.palette == PALETTE_256);
    good_option("--colors", "24bit", &o);
    CHECK(o.palette_given && o.palette == PALETTE_24BIT);
    WRONG("--colors", "8", "is unknown", modes);
    WRONG("--colors", "", "is unknown", modes);

    static const char seconds[] = "(above 0, up to 1000000000)";
    good_option("--time", "0.000000001", &o);
    CHECK_NUMBER(o.player.time, 1);
    good_option("--time", "2.5", &o);
    CHECK_NUMBER(o.player.time, 2500000000);
    good_option("--time", "1000000000", &o);
    CHECK_NUMBER(o.player.time, 1000000000 * (long long)NUMBER_ONE);
    WRONG("--time", "0", "is too small", seconds);
    WRONG("--time", "0.0", "is too small", seconds);
    WRONG("--time", "1000000000.1", "is too large", seconds);
    WRONG("--time", "-1", "is not a number", seconds);
    WRONG("--time", "", "is not a number", seconds);
    WRONG("--time", "inf", "is not a number", seconds);

    static const char frames[] = "(1 to 18446744073709551615)", seeds[] = "(0 to 18446744073709551615)";
    good_option("--frames", "1", &o);
    CHECK(o.player.frames == 1);
    good_option("--frames", "18446744073709551615", &o);
    CHECK(o.player.frames == UINT64_MAX);
    WRONG("--frames", "0", "is too small", frames);
    WRONG("--frames", "18446744073709551616", "is too large", frames);
    WRONG("--frames", "", NO_NUMBER, frames);
    WRONG("--frames", "-3", NO_NUMBER, frames);
    good_option("--seed", "0", &o);
    CHECK(o.seed_given && o.seed == 0);
    good_option("--seed", "18446744073709551615", &o);
    CHECK(o.seed_given && o.seed == UINT64_MAX);
    WRONG("--seed", "18446744073709551616", "is too large", seeds);
    WRONG("--seed", "", NO_NUMBER, seeds);
    WRONG("--seed", "-1", NO_NUMBER, seeds);

    good_option("--any-key", NULL, &o);
    CHECK(o.player.any_key);

    static const char size[] = "(COLUMNSxROWS, 1x1 to 1000x1000)";
    static const char *const no_size[] = { "", "80", "80x", "x24", "0x24", "80x0", "1001x1", "1x1001",
                                           "80x24x1", "80X24", "-1x5", "80 x 24", "000000000000000000000000000001x1" };
    good_option("--print", "1x1", &o);
    CHECK(o.print_columns == 1 && o.print_rows == 1);
    good_option("--print", "1000x1000", &o);
    CHECK(o.print_columns == 1000 && o.print_rows == 1000);
    for (size_t i = 0; i < sizeof no_size / sizeof no_size[0]; ++i)
        WRONG("--print", no_size[i], "is not a size", size);

    check_case("%s", "several options");
    char *many[] = { name, "-Bbd5", "-l", "3-4", "-d", "6", "-c=red", NULL };
    CHECK_NUMBER(options_read(&o, 7, many, &problem), OPTIONS_WRONG); /* -c takes "=red" */
    CHECK_NUMBER(options_read(&o, 6, many, &problem), OPTIONS_RUN);
    CHECK(o.player.delay == 6 && o.player.bold && o.rain.shortest == 3 && o.rain.longest == 4);
    CHECK_NUMBER(read_one("--help", NULL, &o, &problem), OPTIONS_HELP);
    CHECK_NUMBER(read_one("-h", NULL, &o, &problem), OPTIONS_HELP);
    CHECK_NUMBER(read_one("--version", NULL, &o, &problem), OPTIONS_VERSION);
}

void test_help(void)
{
    static const char *const words[] = {
        "-d, --delay", "-l, --length", "-g, --gap", "-r, --rate", "-c, --color", "-v, --variance",
        "-b, --bold", "-B, --no-bold", "-C, --chars", "--colors", "-t, --time", "-n, --frames",
        "-s, --seed", "--any-key", "--print", "-h, --help", "--version",
        /* limits and defaults */
        "(1 to 10000) [50]", "(1 to 1000) [5-25]", "(0 to 1000) [10]", "(0.1 to 100) [7]",
        "(0 to 255) [25]", "[green = 199919]", "0 to 18446744073709551615", "1x1 to 1000x1000",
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

/* 200 x 50, usual settings: less than 300 kB in one second of 20 pictures. */
void test_output_rate(void)
{
    struct painter painter = { .bold = true };
    struct picture picture = { 0 };
    struct characters characters;
    struct text text = { 0 };
    struct rain rain;
    size_t largest = 0, second = 0;

    CHECK(characters_make(&characters, SET_ASCII));
    painter.glyphs = characters.glyphs;
    begin(&rain, &usual, 21, 200, 50);
    CHECK(painter_clear(&painter, 200, 50, &text));
    for (int i = 1; i <= 2000; ++i) {
        step(&rain);
        draw(&rain, &picture, 200, 50);
        painter_paint(&painter, &picture, &text);
        second += text.size;
        text_clear(&text);
        if (i % 20 == 0) {
            largest = second > largest ? second : largest;
            second = 0;
        }
    }
    check_case("%d bytes in the busiest second", (int)largest);
    CHECK(largest < 300000 && largest > 10000);
    text_free(&text);
    characters_free(&characters);
    rain_free(&rain);
    picture_free(&picture);
    painter_free(&painter);
}
