/*
 * The pipes: each one adds a piece in every picture, goes on straight or bends,
 * and comes in at the opposite side when it leaves the window.
 *
 * The time from an empty window to the next one is a round. All random numbers of
 * a pipe depend only on the seed, the number of the round and the number of the
 * pipe.
 */
#ifndef PLUMBING_H
#define PLUMBING_H

#include "picture.h"
#include "random.h"
#include "style.h"

#include <stdbool.h>
#include <stdint.h>

/* A chance of 100 percent, in billionths of a percent. */
#define PLUMBING_ALWAYS UINT64_C(100000000000)

struct plumbing_rules {
    int pipes;             /* how many grow at the same time */
    uint64_t turn;         /* chance of a bend */
    int fill;              /* percent of the places that end a round; 100: none do */
    bool join;             /* lines that meet are connected */
    bool any_hue;          /* a strong colour of any hue instead of the next two */
    struct colour colour;
    int variance;
    enum palette palette;
};

enum turn { TURN_NONE, TURN_LEFT, TURN_RIGHT };

struct pipe {
    int column, row;          /* the place of the next piece, from 0 */
    enum direction direction; /* in which it comes to this place */
    ink ink;
    struct random random;
};

struct plumbing {
    struct plumbing_rules rules;
    uint64_t seed;
    uint64_t rounds;          /* begun up to now */
    struct pipe *pipes;
    struct picture picture;   /* a glyph is the set of open sides */
    size_t covered;           /* places that are not empty */
    bool begin;               /* the next step begins a round */
};

/* False if memory runs out. */
bool plumbing_start(struct plumbing *plumbing, const struct plumbing_rules *rules, uint64_t seed);

/* A new size. The next step begins a round in it. False if memory runs out. */
bool plumbing_resize(struct plumbing *plumbing, int columns, int rows);

/* The next step begins a round. */
void plumbing_again(struct plumbing *plumbing);

/* One piece for each pipe. */
void plumbing_step(struct plumbing *plumbing);

/* So many places are covered that the round is over. */
bool plumbing_full(const struct plumbing *plumbing);

/* What a step consists of: an empty window with new pipes, and one piece of one
 * pipe with a given decision. */
void plumbing_begin(struct plumbing *plumbing);
void plumbing_lay(struct plumbing *plumbing, struct pipe *pipe, enum turn turn);

void plumbing_free(struct plumbing *plumbing);

#endif
