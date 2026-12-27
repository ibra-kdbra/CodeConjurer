/* Lines and columns. */
#include "internal.h"

void position_start(position *p)
{
    *p = (position){ 0, 1, 1, false };
}

static void next_line(position *p)
{
    p->line++;
    p->column = 1;
    p->after_cr = false;
}

void position_mark(position *p, char c, item *token)
{
    /* A CR ends a line, but a CR LF does so only after the LF. */
    if (p->after_cr && c != '\n')
        next_line(p);
    token->has_position = true;
    token->offset = p->offset;
    token->line = p->line;
    token->column = p->column;
}

void position_advance(position *p, const char *text, size_t length)
{
    size_t i;

    for (i = 0; i < length; i++) {
        if (p->after_cr && text[i] != '\n')
            next_line(p);
        p->column++;
        if (text[i] == '\n')
            next_line(p);
        else if (text[i] == '\r')
            p->after_cr = true;
    }
    p->offset += length;
}
