#include "plumbing.h"

#include <stdlib.h>

bool plumbing_start(struct plumbing *plumbing, const struct plumbing_rules *rules, uint64_t seed)
{
    *plumbing = (struct plumbing){ .rules = *rules, .seed = seed, .begin = true };
    plumbing->pipes = calloc((size_t)rules->pipes, sizeof *plumbing->pipes);
    return plumbing->pipes != NULL;
}

bool plumbing_resize(struct plumbing *plumbing, int columns, int rows)
{
    if (!picture_resize(&plumbing->picture, columns, rows))
        return false;
    plumbing->covered = 0;
    plumbing->begin = true;
    return true;
}

void plumbing_again(struct plumbing *plumbing)
{
    plumbing->begin = true;
}

static ink new_colour(const struct plumbing_rules *rules, struct random *random)
{
    struct colour colour = rules->any_hue ? colour_strong(random)
                                          : colour_vary(rules->colour, rules->variance, random);
    return colour_ink(colour, rules->palette);
}

void plumbing_begin(struct plumbing *plumbing)
{
    uint64_t round = plumbing->rounds++;
    struct random seeds = random_branch(plumbing->seed, round);

    picture_clear(&plumbing->picture);
    plumbing->covered = 0;
    plumbing->begin = false;
    for (int i = 0; i < plumbing->rules.pipes; ++i) {
        struct pipe *pipe = &plumbing->pipes[i];
        pipe->random = random_branch(seeds.state, (uint64_t)i);
        pipe->column = (int)random_below(&pipe->random, (uint64_t)plumbing->picture.columns);
        pipe->row = (int)random_below(&pipe->random, (uint64_t)plumbing->picture.rows);
        pipe->direction = (enum direction)random_below(&pipe->random, 4);
        pipe->ink = new_colour(&plumbing->rules, &pipe->random);
    }
}

/* Moves by one place. True if the pipe has passed an edge. */
static bool move(struct pipe *pipe, int columns, int rows)
{
    int column = pipe->column + (pipe->direction == RIGHT) - (pipe->direction == LEFT);
    int row = pipe->row + (pipe->direction == DOWN) - (pipe->direction == UP);

    pipe->column = (column + columns) % columns;
    pipe->row = (row + rows) % rows;
    return pipe->column != column || pipe->row != row;
}

void plumbing_lay(struct plumbing *plumbing, struct pipe *pipe, enum turn turn)
{
    static const int steps[] = { [TURN_NONE] = 0, [TURN_LEFT] = 3, [TURN_RIGHT] = 1 };
    struct cell *cell = picture_at(&plumbing->picture, pipe->column, pipe->row);
    unsigned from = OPEN((pipe->direction + 2) % 4);

    pipe->direction = (enum direction)(((int)pipe->direction + steps[turn]) % 4);
    unsigned sides = from | OPEN(pipe->direction);

    plumbing->covered += cell->glyph == 0;
    cell->glyph = plumbing->rules.join ? cell->glyph | sides : sides;
    cell->ink = pipe->ink;
    if (move(pipe, plumbing->picture.columns, plumbing->picture.rows))
        pipe->ink = new_colour(&plumbing->rules, &pipe->random);
}

void plumbing_step(struct plumbing *plumbing)
{
    if (plumbing->begin || plumbing_full(plumbing))
        plumbing_begin(plumbing);
    for (int i = 0; i < plumbing->rules.pipes; ++i) {
        struct pipe *pipe = &plumbing->pipes[i];
        enum turn turn = TURN_NONE;
        if (random_chance(&pipe->random, plumbing->rules.turn, PLUMBING_ALWAYS))
            turn = random_below(&pipe->random, 2) == 0 ? TURN_LEFT : TURN_RIGHT;
        plumbing_lay(plumbing, pipe, turn);
    }
}

bool plumbing_full(const struct plumbing *plumbing)
{
    int fill = plumbing->rules.fill;

    return fill < 100
        && plumbing->covered * 100 >= picture_places(&plumbing->picture) * (size_t)fill;
}

void plumbing_free(struct plumbing *plumbing)
{
    free(plumbing->pipes);
    plumbing->pipes = NULL;
    picture_free(&plumbing->picture);
}
