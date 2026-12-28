/* The languages and how a line of each of them is coloured. */
#ifndef MOJAN_SYNTAX_H
#define MOJAN_SYNTAX_H

#include "platform.h"

enum face {
    FACE_TEXT,
    FACE_KEYWORD,
    FACE_TYPE,
    FACE_NUMBER,
    FACE_STRING,
    FACE_ESCAPE,
    FACE_COMMENT,
    FACE_PREPROCESSOR,
    FACE_HEADER,
    FACE_FUNCTION,
    FACE_HEADING,
    /* not part of a language */
    FACE_SPECIAL, /* characters that cannot be shown */
    FACE_EDGE,    /* the line goes on beyond the window */
    FACE_BELOW,   /* rows below the text */
    FACE_STATUS,
    FACE_MESSAGE,
    FACE_COUNT
};

struct language {
    const char *name;
    const char *title;    /* in the status row */
    const char *patterns; /* ".c .h", or whole names such as "Makefile" */
    bool any_case;        /* patterns are compared without regard to case */
    bool prose;           /* quotes are not doubled */
};

struct word {
    const char *s;
    uint32_t len;
    uint8_t face;
};

struct syntax {
    const struct language *lang; /* NULL: no colours */
    int dialect;
    struct word *words; /* hash table */
    size_t word_room;
    /* Every state in which a line can end has a number; 0 is the state of the first line. */
    char *states;
    size_t states_len, states_room;
    struct state_slot {
        uint32_t hash, at, len, id;
    } *slots;
    size_t slot_room;
    uint32_t *state_at;
    size_t state_count, state_room;
    bool failed; /* memory was short: colours are switched off */
};

const struct language *language_list(size_t *count);
const struct language *language_by_name(const char *name);
/* Finds the language from the file name, then from the first line of the text. */
const struct language *language_detect(const char *path, const char *line, size_t n);

/* Without memory, the syntax is left without a language and `failed` is set. */
void syntax_init(struct syntax *s, const struct language *lang);
void syntax_free(struct syntax *s);
/* Returns the state after the line; `faces` may be NULL. */
uint32_t syntax_line(struct syntax *s, uint32_t state, const char *line, size_t n, uint8_t *faces);

#endif
