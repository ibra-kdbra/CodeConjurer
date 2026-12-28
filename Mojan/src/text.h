/* The text of a document: a list of lines in a gap buffer.
 *
 * Every line but the last ends with '\n' in the store, so the lines put together are exactly the
 * bytes of the text. Whether the last line gets a line end in the file is a property of the
 * document (see doc.h). A line from the opened file points into the block that was read; it gets
 * memory of its own when it is changed. */
#ifndef MOJAN_TEXT_H
#define MOJAN_TEXT_H

#include "platform.h"

struct pos {
    size_t line, off; /* both start at 0; `off` counts bytes */
};

struct line {
    char *s;
    size_t len;     /* with the line end */
    size_t room;    /* 0: the bytes belong to the block */
    uint32_t state; /* highlighting state at the start of the line, see highlight.h */
};

struct text {
    struct line *v;
    size_t room, count, gap; /* the gap lies before line `gap` */
    char *block;
    size_t bytes;
};

#define STATE_UNKNOWN UINT32_MAX

bool text_init(struct text *t);
/* Takes over `block`, which came from mem_alloc, unless false is returned. */
bool text_adopt(struct text *t, char *block, size_t n);
void text_free(struct text *t);

struct line *text_line(const struct text *t, size_t i);
/* Bytes of the line without its line end. */
size_t text_len(const struct text *t, size_t i);
struct pos text_end(const struct text *t);

int pos_compare(struct pos a, struct pos b);
/* Where `p` gets to when the bytes are inserted there. */
struct pos pos_after(struct pos p, const char *s, size_t n);

/* Number of bytes from `a` to `b`, and a copy of them. */
size_t text_span(const struct text *t, struct pos a, struct pos b);
void text_copy(const struct text *t, struct pos a, struct pos b, char *out);

/* Puts `n` bytes in place of the text from `a` to `b`. Without enough memory nothing changes and
 * false is returned. `s` must not point into the text. */
bool text_replace(struct text *t, struct pos a, struct pos b, const char *s, size_t n);

#endif
