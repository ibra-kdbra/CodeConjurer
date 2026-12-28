#include "highlight.h"

#include <string.h>

void highlight_reset(struct highlight *h, const struct language *lang)
{
    syntax_free(&h->syntax);
    syntax_init(&h->syntax, lang);
    h->known = 1;
    h->from = h->to = 0;
}

void highlight_free(struct highlight *h)
{
    syntax_free(&h->syntax);
}

void highlight_edited(struct highlight *h, size_t first, size_t removed, size_t added)
{
    if (h->known > first + 1) {
        /* The states behind the change were right a moment ago and mostly still are. */
        if (h->known > first + removed + 1) {
            h->from = first + added + 1;
            h->to = h->known - removed + added;
        } else {
            h->from = h->to = 0;
        }
        h->known = first + 1;
    } else if (h->to > h->from) {
        if (first + removed < h->from) {
            h->from = h->from - removed + added;
            h->to = h->to - removed + added;
        } else if (first + removed + 1 >= h->to) {
            h->to = first + 1 > h->from ? first + 1 : h->from;
        } else {
            h->from = first + added + 1;
            h->to = h->to - removed + added;
        }
    }
}

static uint32_t end_state(struct highlight *h, const struct text *t, size_t line, uint8_t *faces)
{
    const struct line *l = text_line(t, line);
    size_t n = text_len(t, line);
    uint32_t state = l->state == STATE_UNKNOWN ? 0 : l->state;

    if (n > HIGHLIGHT_LINE_LIMIT) {
        if (faces)
            memset(faces, FACE_TEXT, n);
        return state;
    }
    return syntax_line(&h->syntax, state, n ? l->s : "", n, faces);
}

bool highlight_advance(struct highlight *h, struct text *t, size_t line, size_t budget)
{
    size_t used = 0;

    if (!h->syntax.lang)
        return true;
    if (line >= t->count)
        line = t->count - 1;
    while (h->known <= line) {
        struct line *l = text_line(t, h->known);
        uint32_t state;

        if (used > budget)
            return false;
        used += text_line(t, h->known - 1)->len + 16;
        state = end_state(h, t, h->known - 1, NULL);
        if (h->known >= h->from && h->known < h->to && l->state == state) {
            h->known = h->to;
            h->from = h->to = 0;
        } else {
            l->state = state;
            h->known++;
        }
    }
    return true;
}

void highlight_line(struct highlight *h, const struct text *t, size_t line, uint8_t *faces)
{
    if (h->syntax.lang)
        end_state(h, t, line, faces);
    else
        memset(faces, FACE_TEXT, text_len(t, line));
}
