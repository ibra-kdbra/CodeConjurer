#include "rain.h"

#include <stdlib.h>

/* The columns begin at different moments within this many pictures. Without it,
 * a rate of 100 percent would start with a closed wall. */
#define FIRST_MOMENTS 25

void rain_start(struct rain *rain, const struct rain_rules *rules, uint64_t seed)
{
    *rain = (struct rain){ .rules = *rules, .seed = seed };
}

bool rain_cover(struct rain *rain, int columns, int rows)
{
    if (columns > rain->columns) {
        struct column *column = realloc(rain->column, (size_t)columns * sizeof *column);
        if (column == NULL)
            return false;
        rain->column = column;
        for (int i = rain->columns; i < columns; ++i) {
            struct random random = random_branch(rain->seed, (uint64_t)i);
            /* The first column does not wait: the narrowest window is never
             * empty without need. */
            uint64_t wait = i == 0 ? 0 : random_below(&random, FIRST_MOMENTS);
            column[i] = (struct column){ .random = random, .open = rain->pictures + wait };
        }
        rain->columns = columns;
    }
    if (rows > rain->rows)
        rain->rows = rows;
    return true;
}

static struct drop *drop_at(const struct column *column, uint32_t number)
{
    return &column->drops[(column->oldest + number) % column->room];
}

/* Adds an empty entry for the newest line. */
static struct drop *add_drop(struct column *column)
{
    if (column->count == column->room) {
        uint32_t room = column->room == 0 ? 4 : 2 * column->room;
        struct drop *drops = malloc(room * sizeof *drops);
        if (drops == NULL)
            return NULL;
        for (uint32_t i = 0; i < column->count; ++i)
            drops[i] = *drop_at(column, i);
        free(column->drops);
        column->drops = drops;
        column->oldest = 0;
        column->room = room;
    }
    return drop_at(column, column->count++);
}

/* The colours of head and tail are taken from few steps. Lines then share them,
 * and the painter can write many places with one change of the colour. */
#define COARSE 16

static uint8_t brighter(uint8_t channel)
{
    int missing = (255 - channel) * 2 / 5;
    return (uint8_t)(255 - missing / COARSE * COARSE);
}

static uint8_t darker(uint8_t channel)
{
    return (uint8_t)(channel * 3 / 5 / COARSE * COARSE);
}

static void choose_colours(const struct rain_rules *rules, struct drop *drop, struct random *random)
{
    struct colour body = colour_vary(rules->colour, rules->variance, random);
    struct colour head = { brighter(body.red), brighter(body.green), brighter(body.blue) };
    struct colour tail = { darker(body.red), darker(body.green), darker(body.blue) };

    drop->head = colour_ink(head, rules->palette);
    drop->body = colour_ink(body, rules->palette);
    /* Of 16 colours the nearest dark one is often black, which is nothing at all
     * on most terminals. */
    drop->tail = rules->palette == PALETTE_16 ? drop->body : colour_ink(tail, rules->palette);
}

static bool step_column(const struct rain *rain, struct column *column, uint64_t picture)
{
    const struct rain_rules *rules = &rain->rules;

    /* All lines are equally fast, so the oldest one leaves first. */
    while (column->count > 0) {
        const struct drop *oldest = drop_at(column, 0);
        if (picture < oldest->start + (uint64_t)(rain->rows + oldest->length - 1))
            break;
        column->oldest = (column->oldest + 1) % column->room;
        --column->count;
    }

    if (picture < column->open || !random_chance(&column->random, rules->rate, RAIN_ALWAYS))
        return true;
    struct drop *drop = add_drop(column);
    if (drop == NULL)
        return false;
    drop->start = picture;
    drop->length = random_between(&column->random, rules->shortest, rules->longest);
    drop->characters = random_next(&column->random);
    choose_colours(rules, drop, &column->random);
    column->open = picture + (uint64_t)(drop->length + rules->gap);
    return true;
}

bool rain_step(struct rain *rain)
{
    uint64_t picture = rain->pictures;

    for (int i = 0; i < rain->columns; ++i)
        if (!step_column(rain, &rain->column[i], picture))
            return false;
    ++rain->pictures;
    return true;
}

/* The character of a line in a row is a fixed member of a random sequence. That
 * is why it stays the same while the line passes, without being stored. */
static uint32_t character(const struct rain *rain, const struct drop *drop, int row)
{
    struct random random = random_skip(random_start(drop->characters), (uint64_t)row);
    return 1 + (uint32_t)random_below(&random, rain->rules.glyphs);
}

static void draw_drop(const struct rain *rain, const struct drop *drop, struct picture *picture,
                      int column)
{
    int64_t head = (int64_t)(rain->pictures - 1 - drop->start);
    int64_t first = head - drop->length + 1;
    int64_t last = head < picture->rows ? head : picture->rows - 1;

    for (int64_t row = first < 0 ? 0 : first; row <= last; ++row) {
        struct cell *cell = picture_at(picture, column, (int)row);
        int64_t behind = head - row;
        cell->glyph = character(rain, drop, (int)row);
        cell->ink = behind == 0                     ? drop->head
                    : 3 * behind >= 2 * drop->length ? drop->tail
                                                     : drop->body;
    }
}

void rain_draw(const struct rain *rain, struct picture *picture)
{
    int columns = picture->columns < rain->columns ? picture->columns : rain->columns;

    picture_clear(picture);
    for (int i = 0; i < columns; ++i)
        for (uint32_t k = 0; k < rain->column[i].count; ++k)
            draw_drop(rain, drop_at(&rain->column[i], k), picture, i);
}

void rain_free(struct rain *rain)
{
    for (int i = 0; i < rain->columns; ++i)
        free(rain->column[i].drops);
    free(rain->column);
    rain->column = NULL;
    rain->columns = 0;
}
