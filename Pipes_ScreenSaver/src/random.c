#include "random.h"

#define STEP UINT64_C(0x9E3779B97F4A7C15)

static uint64_t scramble(uint64_t value)
{
    value = (value ^ (value >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    value = (value ^ (value >> 27)) * UINT64_C(0x94D049BB133111EB);
    return value ^ (value >> 31);
}

struct random random_start(uint64_t seed)
{
    struct random random = { seed };
    return random;
}

struct random random_skip(struct random from, uint64_t count)
{
    from.state += count * STEP;
    return from;
}

struct random random_branch(uint64_t seed, uint64_t number)
{
    struct random root = random_skip(random_start(seed), number);
    return random_start(random_next(&root));
}

uint64_t random_next(struct random *random)
{
    random->state += STEP;
    return scramble(random->state);
}

uint64_t random_below(struct random *random, uint64_t bound)
{
    /* 2^64 is not a multiple of most bounds. The numbers of the incomplete last
     * group are thrown away, otherwise small results came up more often. That group
     * is smaller than the bound, so its exact size is rarely needed. */
    uint64_t value;

    do
        value = random_next(random);
    while (value > UINT64_MAX - bound && value > UINT64_MAX - (UINT64_MAX % bound + 1) % bound);
    return value % bound;
}

int random_between(struct random *random, int low, int high)
{
    uint64_t span = (uint64_t)((int64_t)high - low) + 1;
    return (int)(low + (int64_t)random_below(random, span));
}

bool random_chance(struct random *random, uint64_t part, uint64_t whole)
{
    return random_below(random, whole) < part;
}
