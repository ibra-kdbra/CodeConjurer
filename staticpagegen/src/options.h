/* The command line. */
#ifndef OPTIONS_H
#define OPTIONS_H

#include "mem.h"
#include "publish.h"

enum action {
    ACTION_PUBLISH,
    ACTION_PRINT,   /* print `text` on standard output */
    ACTION_REJECT   /* `text` says what is wrong */
};

struct options {
    enum action action;
    struct settings settings;
    struct buf text;
    char port[8];
};

/* `arguments` is argv. The settings point into it, so it has to stay as it is. */
void options_read(struct options *options, int count, char *const *arguments);
void options_free(struct options *options);

#endif
