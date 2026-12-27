/* The command line of pipes. */
#ifndef OPTIONS_H
#define OPTIONS_H

#include "arguments.h"
#include "player.h"
#include "plumbing.h"
#include "style.h"

struct options {
    struct player_rules player;
    struct plumbing_rules plumbing; /* without the palette, which depends on more */
    uint64_t warmup;                /* pictures before the first one */
    bool style_given;
    enum style style;
    bool palette_given;
    enum palette palette;
    bool seed_given;
    uint64_t seed;
    int print_columns, print_rows;  /* 0: show the pipes on the terminal */
};

enum options_result {
    OPTIONS_RUN,
    OPTIONS_HELP,
    OPTIONS_VERSION,
    OPTIONS_WRONG /* the problem says why */
};

enum options_result options_read(struct options *options, int count, char **arguments,
                                 struct problem *problem);

extern const char options_help[];

#endif
