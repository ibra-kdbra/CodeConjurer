/*
 * Random numbers that are the same on every machine.
 *
 * The generator is SplitMix64 (G. L. Steele, D. Lea, C. H. Flood: "Fast
 * Splittable Pseudorandom Number Generators", OOPSLA 2014) with the usual
 * constants. Its state is a plain counter, so any later number of the sequence
 * can be reached in one step; random_skip() makes use of that.
 */
#ifndef RANDOM_H
#define RANDOM_H

#include <stdbool.h>
#include <stdint.h>

struct random {
    uint64_t state;
};

struct random random_start(uint64_t seed);

/* A generator of its own for each number, all of them given by one seed. */
struct random random_branch(uint64_t seed, uint64_t number);

/* The same generator, `count` numbers later. */
struct random random_skip(struct random from, uint64_t count);

uint64_t random_next(struct random *random);

/* Every number from 0 to bound - 1 with exactly the same chance; bound > 0. */
uint64_t random_below(struct random *random, uint64_t bound);

/* Every number from low to high, both included, with the same chance. */
int random_between(struct random *random, int low, int high);

/* True in `part` of `whole` cases. */
bool random_chance(struct random *random, uint64_t part, uint64_t whole);

#endif
