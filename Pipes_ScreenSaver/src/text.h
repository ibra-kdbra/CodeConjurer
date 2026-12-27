/*
 * A growing row of bytes. If memory runs out, `failed` is set and further
 * additions are ignored, so that callers check once at the end.
 */
#ifndef TEXT_H
#define TEXT_H

#include <stdbool.h>
#include <stddef.h>

struct text {
    char *bytes;
    size_t size;
    size_t room;
    bool failed;
};

void text_add(struct text *text, const char *bytes, size_t size);
void text_string(struct text *text, const char *string);
void text_number(struct text *text, unsigned number);

/* Empties the text and keeps its memory for the next use. */
void text_clear(struct text *text);
void text_free(struct text *text);

#endif
