/* Directories: which of them can be trusted, and the private one in which a program is built. */
#ifndef PLACE_H
#define PLACE_H

#include "base.h"

/*
 * Null if nobody but the current user and root can change what is found under this path: the path itself and every
 * directory above it belongs to one of them, and others can write only to directories with the sticky bit. Otherwise
 * the reason. The path must exist.
 */
const char *why_untrusted(const char *path);

/* The same question for the closest directory above the path that exists already. */
const char *why_untrusted_above(const char *path);

struct place {
    char *path;
    bool can_run;           /* programs in it can be started */
    struct timespec start;  /* files with a later change time were changed after this moment */
};

/* Creates the private directory. It is removed by leave_place(), and by fail(). Does not return without one. */
void enter_place(struct place *place);
void leave_place(void);

/* Lets a helper remove the directory as soon as this process has become another program, or has ended. */
void leave_place_later(void);

/* Removes what calls that were killed have left behind. */
void remove_old_places(void);

bool has_little_space(const char *path);

#endif
