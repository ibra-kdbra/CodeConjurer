/* Search for a row of bytes in one line, in time that grows only with the length of the line. */
#ifndef MOJAN_FIND_H
#define MOJAN_FIND_H

#include "text.h"

struct finder {
    char *what;
    size_t len;
    size_t *back; /* how much of `what` still fits after a mismatch */
    bool any_case;
};

/* A place inside a line where a search goes on. Starts as zero. */
struct find_place {
    size_t at, fits;
};

/* False without memory; the finder keeps what it had then. An empty text finds nothing. */
bool finder_set(struct finder *f, const char *s, size_t n, bool any_case);
void finder_free(struct finder *f);
/* Does the text have a capital letter? */
bool has_capital(const char *s, size_t n);

/* Next match in the line behind `p`, also one that overlaps the match before. */
bool finder_next(const struct finder *f, const char *s, size_t n, struct find_place *p,
                 size_t *start);

/* First match that starts at `from` or behind it, up to the end of the text. */
bool finder_forward(const struct finder *f, const struct text *t, struct pos from,
                    struct pos *found);
/* Last match that starts before `from`. */
bool finder_backward(const struct finder *f, const struct text *t, struct pos from,
                     struct pos *found);
/* Number of matches, and of those that start before `at` or there. */
size_t finder_count(const struct finder *f, const struct text *t, struct pos at, size_t *upto);

#endif
