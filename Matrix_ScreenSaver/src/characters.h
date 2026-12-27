/* The characters that the rain consists of. */
#ifndef CHARACTERS_H
#define CHARACTERS_H

#include "arguments.h"
#include "picture.h"

#include <stdint.h>

/* Entry 0 is the empty place, 1 to count are the characters. */
struct characters {
    struct glyph *glyphs;
    uint32_t count;
};

enum character_set { SET_ASCII, SET_DIGITS, SET_BINARY, SET_KATAKANA };

/* False if the name is unknown. */
bool characters_name(const char *name, enum character_set *set);

/* A set by its name. False if memory runs out. */
bool characters_make(struct characters *characters, enum character_set set);

enum own_characters { OWN_GOOD, OWN_WRONG, OWN_NO_MEMORY };

/* The characters of a text in the encoding of the locale. Each has to be visible
 * and one column wide; `wrong` says what is not. */
enum own_characters characters_own(struct characters *characters, const char *text,
                                   const char **wrong);

void characters_free(struct characters *characters);

/* True if the locale writes characters as UTF-8. */
bool locale_is_utf8(void);

#endif
