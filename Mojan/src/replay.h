/* The editor without a terminal: keys come from a file, the result is printed. */
#ifndef MOJAN_REPLAY_H
#define MOJAN_REPLAY_H

#include "editor.h"
#include "screen.h"

enum dump { DUMP_SCREEN, DUMP_TEXT, DUMP_COLOURS, DUMP_NOTHING };

struct replay_error {
    size_t line, column; /* starting at 1; 0 if the text is fine */
    char what[120];
};

/* Presses the keys that `keys` describes. False with `error` if it cannot be understood; nothing
 * is pressed then. */
bool replay_run(struct editor *e, const char *keys, size_t n, struct replay_error *error);
/* Prints the result. False if that fails. */
bool replay_dump(struct editor *e, enum dump what, FILE *file);

#endif
