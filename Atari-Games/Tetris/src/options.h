#ifndef TETRIS_OPTIONS_H
#define TETRIS_OPTIONS_H

#include "keys.h"
#include "results.h"

#include <stdint.h>

#define TETRIS_VERSION "2.0.0"

typedef struct {
    bool help, version, show_scores, no_scores, letters;
    bool seed_given;
    uint64_t seed;
    int level;
    KeyMap keys;
    const char *scores;   /* NULL: the usual place */
    const char *import;   /* NULL: nothing to take over */
    const char *simulate; /* NULL: a real game */
    char name[NAME_BYTES];
} Options;

/* Returns false after printing a message to standard error. */
bool options_read(Options *options, int count, char *const *arguments);
void options_print_help(void);

#endif
