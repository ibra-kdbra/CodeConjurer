/* The command line of matrix. */
#ifndef OPTIONS_H
#define OPTIONS_H

#include "arguments.h"
#include "characters.h"
#include "player.h"
#include "rain.h"

struct options {
    struct player_rules player;
    struct rain_rules rain;      /* without glyphs and palette, which depend on more */
    enum character_set set;
    const char *own_characters;  /* instead of a set, or NULL */
    bool palette_given;
    enum palette palette;
    bool seed_given;
    uint64_t seed;
    int print_columns, print_rows; /* 0: show the rain on the terminal */
};

enum options_result {
    OPTIONS_RUN,
    OPTIONS_HELP,
    OPTIONS_VERSION,
    OPTIONS_WRONG,    /* the problem says why */
    OPTIONS_NO_MEMORY
};

enum options_result options_read(struct options *options, int count, char **arguments,
                                 struct problem *problem);

extern const char options_help[];

#endif
