/* Messages. One line each, safe for a terminal whatever a file is called. */
#ifndef REPORT_H
#define REPORT_H

#include "platform.h"

#include <stdbool.h>
#include <stdio.h>

struct report {
    FILE *out;
    int verbosity;
    unsigned long problems;
};

/* Something that was asked for is not there; the exit code will be 1. `path` may be NULL. */
void report_problem(struct report *r, const char *path, const char *format, ...) PRINTF_LIKE(3, 4);

/* Something worth knowing that is not a problem. */
void report_note(struct report *r, const char *path, const char *format, ...) PRINTF_LIKE(3, 4);

/* Shown from verbosity `level` on. */
void report_detail(struct report *r, int level, const char *path, const char *format, ...) PRINTF_LIKE(4, 5);

#endif
