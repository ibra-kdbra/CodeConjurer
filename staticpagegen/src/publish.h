/* One run of the program: reads the source, brings the output up to date, and remembers what it did. */
#ifndef PUBLISH_H
#define PUBLISH_H

#include "template.h"

#include <stdbool.h>
#include <stdio.h>

struct settings {
    const char *source;
    const char *output; /* NULL: the working directory */
    bool make[KIND_COUNT];
    bool ignore_links;
    bool all_names;
    bool allow_outside;
    bool force;
    const char *title;
    const char *host;
    const char *port;
    const char *template_file[KIND_COUNT]; /* NULL: the built-in one */
    int verbosity;
};

/* Returns the exit code of the program, 0 or 1. Messages go to `messages`. */
int publish(const struct settings *settings, FILE *messages);

/* Makes a running publish() clean up and return 1 soon. Safe in a signal handler. */
void publish_interrupt(void);

/* "xhtml" or "gopher". */
const char *publish_dir_name(enum kind kind);

#endif
