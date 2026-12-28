/* Helpers that all test programs share. */
#ifndef MOJAN_TEST_SUPPORT_H
#define MOJAN_TEST_SUPPORT_H

#include "platform.h"

#include "editor.h"
#include "replay.h"
#include "screen.h"

#include <stdio.h>

extern int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition))                                                                          \
            fail(__FILE__, __LINE__, #condition);                                                  \
    } while (0)
#define CHECK_NUMBER(got, wanted) check_number(__FILE__, __LINE__, #got, (long long)(got),         \
                                               (long long)(wanted))
#define CHECK_STRING(got, wanted) check_bytes(__FILE__, __LINE__, #got, got, strlen(got), wanted,  \
                                              strlen(wanted))
#define CHECK_BYTES(got, n, wanted, m) check_bytes(__FILE__, __LINE__, #got, got, n, wanted, m)
/* Text of a document or an editor, with a string literal that may contain \0. */
#define CHECK_TEXT(doc, wanted) check_text(__FILE__, __LINE__, doc, wanted, sizeof(wanted) - 1)

void fail(const char *file, int line, const char *what);
void check_number(const char *file, int line, const char *what, long long got, long long wanted);
void check_bytes(const char *file, int line, const char *what, const char *got, size_t n,
                 const char *wanted, size_t m);
void check_text(const char *file, int line, const struct doc *d, const char *wanted, size_t n);

/* Prints the result and returns the exit status. */
int finish(const char *name);

/* The same numbers in every run. */
struct random {
    uint64_t state;
};
uint32_t random_next(struct random *r);
size_t random_below(struct random *r, size_t n);

/* All bytes that saving would write; free() them. */
char *doc_bytes(const struct doc *d, size_t *n);
void load_doc(struct doc *d, const char *s, size_t n);

struct options default_options(void);
/* An editor with this text, of which the keys in the notation of --replay have been pressed. */
struct editor *start_editor(const char *text, size_t n, const char *syntax);
void press_keys(struct editor *e, const char *keys);
void stop_editor(struct editor *e);
/* The screen as text; valid until the next call. */
const char *screen_text(struct editor *e);
const char *screen_colours(struct editor *e);
/* Row `row` of such a text. */
const char *row_of(const char *screen, int row);

#endif
