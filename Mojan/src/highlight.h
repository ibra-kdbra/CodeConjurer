/* Colours for the lines of a text.
 *
 * What a line looks like depends on the state in which the line before it ended, for example
 * inside a comment. The states are kept in the lines and are found from top to bottom, only as
 * far as the screen needs them and in pieces, so that opening a comment at the top of a long file
 * does not block. The result depends on the text alone. */
#ifndef MOJAN_HIGHLIGHT_H
#define MOJAN_HIGHLIGHT_H

#include "syntax.h"
#include "text.h"

struct highlight {
    struct syntax syntax;
    size_t known;    /* lines before this one have the right state */
    size_t from, to; /* states of these lines are right if the first of them is */
};

/* Lines longer than this are shown without colours, and their content does not influence the
 * lines after them. */
#define HIGHLIGHT_LINE_LIMIT ((size_t)256 << 10)

void highlight_reset(struct highlight *h, const struct language *lang);
void highlight_free(struct highlight *h);
/* Lines first+1 ... first+removed were taken out and `added` new ones were put in; the line
 * `first` was changed. */
void highlight_edited(struct highlight *h, size_t first, size_t removed, size_t added);
/* Works towards knowing the state of `line` and looks at about `budget` bytes. True when done. */
bool highlight_advance(struct highlight *h, struct text *t, size_t line, size_t budget);
/* Writes the face of every byte of the line. */
void highlight_line(struct highlight *h, const struct text *t, size_t line, uint8_t *faces);

#endif
