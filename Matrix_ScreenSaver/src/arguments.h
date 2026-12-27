/*
 * Walks through the command line and finds the options in it. Which options
 * there are and what they mean is decided by the caller.
 *
 * Accepted forms: -x, -xy, -x VALUE, -xVALUE, --name, --name VALUE, --name=VALUE.
 */
#ifndef ARGUMENTS_H
#define ARGUMENTS_H

#include <stdbool.h>
#include <stdint.h>

/* One line about what is wrong. */
struct problem {
    char text[400];
};

struct option_form {
    char letter;         /* 0 without a short form */
    const char *name;    /* without the dashes */
    const char *allowed; /* the values it takes, for messages; NULL: takes none */
};

struct arguments {
    int count;
    char **values;
    const struct option_form *forms;
    int form_count;
    int next;            /* index in values */
    const char *letters; /* rest of a group of short options */
};

enum { ARGUMENTS_END = -1, ARGUMENTS_WRONG = -2 };

void arguments_start(struct arguments *arguments, int count, char **values,
                     const struct option_form *forms, int form_count);

/* Index of the next option in forms, or one of the two values above. */
int arguments_next(struct arguments *arguments, const char **value, struct problem *problem);

/* "--name: value ... (allowed)" with `wrong` in the middle. */
void problem_with(struct problem *problem, const struct option_form *form, const char *value,
                  const char *wrong);

/* A text from outside, made fit for a message: control characters and bytes that
 * are no characters are left out, and long texts are cut. */
void printable_text(const char *text, char *result, int size);

/* These read a value and describe the problem if it is wrong. */
bool value_whole(const struct option_form *form, const char *value, uint64_t least, uint64_t most,
                 uint64_t *number, struct problem *problem);
bool value_decimal(const struct option_form *form, const char *value, uint64_t least,
                   uint64_t most, uint64_t *number, struct problem *problem);

/* "80x24", each number from 1 to `most`. */
bool value_size(const struct option_form *form, const char *value, int most, int *columns,
                int *rows, struct problem *problem);

#endif
