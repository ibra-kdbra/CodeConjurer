/* A game in the terminal, and one without. */
#ifndef TETRIS_PLAY_H
#define TETRIS_PLAY_H

#include "options.h"
#include "rules.h"

#include <stdio.h>

typedef enum { ENDED_BY_RULES, ENDED_BY_PLAYER, ENDED_BY_SIGNAL, TERMINAL_GONE } Ending;

/* Plays until the end and leaves the terminal as it was. `best` is shown during the game.
 * Returns false and sets errno if the terminal cannot be prepared. */
bool play_in_terminal(const Options *options, uint64_t seed, long long best, Game *game, Ending *ending);

/* Plays the keys of the text and prints the end. Returns false after a message if a key is unknown. */
bool play_text(const Options *options, uint64_t seed, FILE *output);

#endif
