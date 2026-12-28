/* Words with a colour, for each language. */
#ifndef MOJAN_WORDS_H
#define MOJAN_WORDS_H

#include "syntax.h"

enum dialect {
    LANG_C, LANG_CPP, LANG_CSHARP, LANG_JAVA, LANG_JS, LANG_JSON, LANG_MAKE, LANG_MARKDOWN,
    LANG_PYTHON, LANG_SHELL, LANG_SQL, LANG_TS, LANG_COUNT
};

struct word_group {
    uint8_t face;
    const char *words; /* separated by blanks */
};

/* Ends with a group without words. */
const struct word_group *words_of(enum dialect d);

#endif
