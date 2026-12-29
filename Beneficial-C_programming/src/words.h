/* Splits one text into words with the quoting rules of the shell, and nothing else of the shell. */
#ifndef WORDS_H
#define WORDS_H

#include "base.h"

struct word {
    const char *text;    /* without the quotes */
    const char *pattern; /* a pattern for glob(3) if the word had *, ? or [...] outside of quotes, else null */
};

struct words {
    struct word *item;
    size_t count;
    size_t room;
};

void words_add(struct words *words, const char *text, const char *pattern);

/*
 * Blanks and tabs separate words, with `lines` also line ends. Returns null, or a text that says what is wrong.
 */
const char *split_words(const char *text, bool lines, struct words *into);

/* The names of the files that match, sorted by their bytes. Every special character of `directory` is taken literally. */
void matching_files(const char *directory, const char *pattern, struct list *into);

/* A text that the shell reads back as this one word. */
char *shell_quoted(const char *text);

#endif
