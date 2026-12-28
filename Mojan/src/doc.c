#include "doc.h"

#include "mem.h"
#include "utf8.h"

#include <string.h>

/* ---- the document as a whole --------------------------------------------------------------- */

bool doc_init(struct doc *d)
{
    memset(d, 0, sizeof *d);
    d->tab_width = 4;
    d->autoclose = true;
    d->tail = TAIL_NEW;
    history_init(&d->history, HISTORY_LIMIT);
    highlight_reset(&d->colours, NULL);
    return text_init(&d->text);
}

void doc_free(struct doc *d)
{
    text_free(&d->text);
    history_free(&d->history);
    highlight_free(&d->colours);
    mem_free(d->clip);
    d->clip = NULL;
}

bool doc_load(struct doc *d, char *block, size_t n)
{
    struct text fresh;
    size_t skip = n >= 3 && memcmp(block, "\xef\xbb\xbf", 3) == 0 ? 3 : 0, len = n, i, crlf = 0;
    int tail = n == skip ? TAIL_NEW : TAIL_NONE;

    if (len > skip && block[len - 1] == '\n') {
        len--;
        tail = TAIL_LF;
        if (len > skip && block[len - 1] == '\r') {
            len--;
            tail = TAIL_CRLF;
        }
    }
    if (skip)
        memmove(block, block + skip, len - skip);
    if (!text_adopt(&fresh, block, len - skip)) {
        if (skip) {
            memmove(block + skip, block, len - skip);
            memcpy(block, "\xef\xbb\xbf", 3);
        }
        return false;
    }
    text_free(&d->text);
    d->text = fresh;
    d->tail = tail;
    d->bom = skip != 0;
    for (i = 0; i + 1 < fresh.count; i++) {
        const struct line *l = text_line(&d->text, i);
        crlf += l->len >= 2 && l->s[l->len - 2] == '\r';
    }
    crlf += tail == TAIL_CRLF;
    d->crlf = crlf * 2 > fresh.count - 1 + (tail == TAIL_LF || tail == TAIL_CRLF);
    d->cursor = d->anchor = (struct pos){0, 0};
    d->selecting = false;
    d->column = 0;
    d->closer_count = 0;
    d->version++;
    history_forget(&d->history);
    history_mark_saved(&d->history);
    highlight_reset(&d->colours, d->colours.syntax.lang);
    return true;
}

bool doc_changed(const struct doc *d)
{
    return !history_is_saved(&d->history);
}

const char *doc_newline(const struct doc *d)
{
    return d->crlf ? "\r\n" : "\n";
}

const char *doc_tail(const struct doc *d)
{
    switch (d->tail) {
    case TAIL_LF: return "\n";
    case TAIL_CRLF: return "\r\n";
    case TAIL_NEW: return text_len(&d->text, d->text.count - 1) ? doc_newline(d) : "";
    default: return "";
    }
}

size_t doc_line_count(const struct doc *d)
{
    size_t n = d->text.count;
    bool empty = text_len(&d->text, n - 1) == 0;

    return n - (empty && (d->tail == TAIL_NEW || d->tail == TAIL_NONE));
}

size_t doc_byte_count(const struct doc *d)
{
    return d->text.bytes + strlen(doc_tail(d)) + (d->bom ? 3 : 0);
}

/* ---- places in the text -------------------------------------------------------------------- */

static const char *line_bytes(const struct doc *d, size_t line)
{
    const char *s = text_line(&d->text, line)->s;

    return s ? s : "";
}

static struct pos valid(const struct doc *d, struct pos p)
{
    size_t len;

    if (p.line >= d->text.count)
        return text_end(&d->text);
    len = text_len(&d->text, p.line);
    p.off = p.off >= len ? len : cluster_snap(line_bytes(d, p.line), len, p.off);
    return p;
}

size_t doc_column(const struct doc *d, struct pos p)
{
    return column_of(line_bytes(d, p.line), text_len(&d->text, p.line), p.off, d->tab_width);
}

bool doc_selection(const struct doc *d, struct pos *a, struct pos *b)
{
    bool forward = pos_compare(d->anchor, d->cursor) <= 0;

    *a = !d->selecting || !forward ? d->cursor : d->anchor;
    *b = !d->selecting || forward ? d->cursor : d->anchor;
    return pos_compare(*a, *b) != 0;
}

void doc_unselect(struct doc *d)
{
    d->selecting = false;
}

/* The automatic closing characters lie behind the cursor in its line. Those that the cursor has
 * passed are ordinary text from then on. */
static void trim_closers(struct doc *d)
{
    size_t len = text_len(&d->text, d->cursor.line);

    if (d->closer_line != d->cursor.line)
        d->closer_count = 0;
    while (d->closer_count &&
           d->cursor.off + d->closers[d->closer_count - 1].from_end > len)
        d->closer_count--;
}

static void place(struct doc *d, struct pos p)
{
    d->cursor = valid(d, p);
    d->column = doc_column(d, d->cursor);
}

void doc_go(struct doc *d, struct pos p)
{
    place(d, p);
    trim_closers(d);
    d->history.sealed = true;
}

enum char_class { BLANK, WORD, SIGN };

static enum char_class class_at(const char *s, size_t n, size_t off)
{
    uint32_t cp;

    if (s[off] == ' ' || s[off] == '\t')
        return BLANK;
    if (utf8_decode(s + off, n - off, &cp) == 0)
        return SIGN;
    return cp == 0xa0 || cp == 0x3000 ? BLANK : cp_is_word(cp) ? WORD : SIGN;
}

static struct pos word_right(const struct doc *d, struct pos p)
{
    const char *s = line_bytes(d, p.line);
    size_t n = text_len(&d->text, p.line);

    if (p.off < n) {
        enum char_class c = class_at(s, n, p.off);
        while (p.off < n && c != BLANK && class_at(s, n, p.off) == c)
            p.off += cluster_at(s, n, p.off, 0, 8).len;
    } else if (p.line + 1 < d->text.count) {
        p = (struct pos){p.line + 1, 0};
        s = line_bytes(d, p.line);
        n = text_len(&d->text, p.line);
    }
    while (p.off < n && class_at(s, n, p.off) == BLANK)
        p.off += cluster_at(s, n, p.off, 0, 8).len;
    return p;
}

static struct pos word_left(const struct doc *d, struct pos p)
{
    const char *s;
    size_t n, i, start = 0;
    enum char_class c, last = BLANK;

    if (p.off == 0) {
        if (p.line == 0)
            return p;
        p.line--;
        p.off = text_len(&d->text, p.line);
    }
    s = line_bytes(d, p.line);
    n = text_len(&d->text, p.line);
    /* From the start of the line: a step to the left can be as long as the line if there are
     * nothing but combining marks, and there may be many of them. */
    for (i = 0; i < p.off; i += cluster_at(s, n, i, 0, 8).len) {
        c = class_at(s, n, i);
        if (c != BLANK && c != last)
            start = i;
        last = c;
    }
    p.off = start;
    return p;
}

static struct pos vertical(const struct doc *d, size_t line)
{
    struct pos p = {line, 0};

    p.off = offset_of(line_bytes(d, line), text_len(&d->text, line), d->column, d->tab_width);
    return p;
}

void doc_move(struct doc *d, enum motion m, bool select, size_t page)
{
    struct pos p = d->cursor;
    const char *s = line_bytes(d, p.line);
    size_t len = text_len(&d->text, p.line), last = d->text.count - 1, blanks = 0;
    bool keep = m == MOVE_UP || m == MOVE_DOWN || m == MOVE_PAGE_UP || m == MOVE_PAGE_DOWN;

    if (page == 0)
        page = 1;
    switch (m) {
    case MOVE_LEFT:
        if (p.off > 0)
            p.off = cluster_prev(s, len, p.off);
        else if (p.line > 0)
            p = (struct pos){p.line - 1, text_len(&d->text, p.line - 1)};
        break;
    case MOVE_RIGHT:
        if (p.off < len)
            p.off += cluster_at(s, len, p.off, 0, 8).len;
        else if (p.line < last)
            p = (struct pos){p.line + 1, 0};
        break;
    case MOVE_UP: p = p.line ? vertical(d, p.line - 1) : p; break;
    case MOVE_DOWN: p = p.line < last ? vertical(d, p.line + 1) : p; break;
    case MOVE_PAGE_UP: p = vertical(d, p.line > page ? p.line - page : 0); break;
    case MOVE_PAGE_DOWN: p = vertical(d, last - p.line > page ? p.line + page : last); break;
    case MOVE_WORD_LEFT: p = word_left(d, p); break;
    case MOVE_WORD_RIGHT: p = word_right(d, p); break;
    case MOVE_HOME:
        while (blanks < len && (s[blanks] == ' ' || s[blanks] == '\t'))
            blanks++;
        p.off = p.off == blanks ? 0 : blanks;
        break;
    case MOVE_LINE_END: p.off = len; break;
    case MOVE_TEXT_START: p = (struct pos){0, 0}; break;
    case MOVE_TEXT_END: p = text_end(&d->text); break;
    }
    if (select && !d->selecting)
        d->anchor = d->cursor;
    d->selecting = select;
    p = valid(d, p);
    d->cursor = p;
    if (!keep)
        d->column = doc_column(d, p);
    trim_closers(d);
    d->history.sealed = true;
}

/* ---- changing ------------------------------------------------------------------------------ */

static bool change(struct doc *d, struct pos a, struct pos b, const char *s, size_t n)
{
    size_t gone = text_span(&d->text, a, b);
    size_t lines = d->text.count;
    int tail = d->tail;
    char *copy = history_prepare(&d->history, a, b, gone, n);

    if (!copy)
        return false;
    text_copy(&d->text, a, b, copy);
    /* A new last line gets a line end in the file, whatever the old one had. */
    if (d->tail == TAIL_NONE && n && memchr(s, '\n', n) &&
        pos_compare(b, text_end(&d->text)) == 0)
        d->tail = TAIL_NEW;
    if (!text_replace(&d->text, a, b, s, n)) {
        history_cancel(&d->history);
        d->tail = tail;
        return false;
    }
    highlight_edited(&d->colours, a.line, b.line - a.line,
                     d->text.count + (b.line - a.line) - lines);
    history_commit(&d->history, a, gone, s, n);
    d->version++;
    return true;
}

static void begin(struct doc *d, enum step_kind kind)
{
    history_begin(&d->history, kind, d->cursor, d->tail, d->now);
}

static void end(struct doc *d, struct pos p)
{
    d->selecting = false;
    place(d, p);
    trim_closers(d);
    history_end(&d->history, d->cursor, d->tail);
}

void doc_step_begin(struct doc *d)
{
    begin(d, STEP_OTHER);
}

bool doc_step_change(struct doc *d, struct pos a, struct pos b, const char *s, size_t n)
{
    return change(d, a, b, s, n);
}

void doc_step_end(struct doc *d)
{
    d->closer_count = 0;
    end(d, d->cursor);
}

/* Applies one change of a step, forwards or backwards. */
static bool apply(struct doc *d, const struct change *c, bool forward)
{
    const char *old = forward ? c->bytes : c->bytes + c->gone;
    const char *fresh = forward ? c->bytes + c->gone : c->bytes;
    struct pos stop = pos_after(c->at, old, forward ? c->gone : c->came);
    size_t lines = d->text.count, removed = stop.line - c->at.line;

    if (!text_replace(&d->text, c->at, stop, fresh, forward ? c->came : c->gone))
        return false;
    highlight_edited(&d->colours, c->at.line, removed, d->text.count + removed - lines);
    d->version++;
    return true;
}

/* Takes back the changes before number `to`; returns how many of them are still in the text. */
static size_t backward(struct doc *d, const struct step *s, size_t to)
{
    while (to > 0 && apply(d, &s->v[to - 1], false))
        to--;
    return to;
}

/* Does the changes from number `from` on again; returns how many are in the text then. */
static size_t forward(struct doc *d, const struct step *s, size_t from)
{
    while (from < s->count && apply(d, &s->v[from], true))
        from++;
    return from;
}

/* After a step could be done neither completely nor not at all: what is there stays. */
static void give_up(struct doc *d)
{
    history_forget(&d->history);
    d->cursor = valid(d, d->cursor);
    d->selecting = false;
}

bool doc_step_abort(struct doc *d)
{
    struct step *s;
    size_t left;

    if (d->history.fresh)
        return true; /* nothing has been changed yet */
    s = &d->history.v[d->history.done - 1];
    left = backward(d, s, s->count);
    if (left == 0) {
        d->tail = s->tail_before;
        history_drop_last(&d->history);
        d->cursor = valid(d, d->cursor);
        return true;
    }
    if (forward(d, s, left) == s->count)
        doc_step_end(d);
    else
        give_up(d);
    return false;
}

enum outcome doc_undo(struct doc *d)
{
    struct history *h = &d->history;
    struct step *s;
    size_t left;

    if (h->done == 0)
        return NOTHING;
    s = &h->v[h->done - 1];
    d->closer_count = 0;
    h->sealed = true;
    left = backward(d, s, s->count);
    if (left > 0) {
        if (forward(d, s, left) < s->count)
            give_up(d);
        return NO_MEMORY;
    }
    h->done--;
    d->tail = s->tail_before;
    d->selecting = false;
    place(d, s->before);
    return DID;
}

enum outcome doc_redo(struct doc *d)
{
    struct history *h = &d->history;
    struct step *s;
    size_t done;

    if (h->done == h->count)
        return NOTHING;
    s = &h->v[h->done];
    d->closer_count = 0;
    h->sealed = true;
    done = forward(d, s, 0);
    if (done < s->count) {
        if (backward(d, s, done) > 0)
            give_up(d);
        return NO_MEMORY;
    }
    h->done++;
    d->selecting = false;
    d->tail = s->tail_after;
    place(d, s->after);
    return DID;
}

enum outcome doc_replace(struct doc *d, struct pos a, struct pos b, const char *s, size_t n)
{
    begin(d, STEP_OTHER);
    if (!change(d, a, b, s, n))
        return NO_MEMORY;
    d->closer_count = 0;
    end(d, pos_after(a, s, n));
    return DID;
}

/* ---- automatic closing --------------------------------------------------------------------- */

static bool closer_here(const struct doc *d)
{
    return d->closer_count > 0 && !d->selecting && d->closer_line == d->cursor.line &&
           d->cursor.off + d->closers[d->closer_count - 1].from_end ==
               text_len(&d->text, d->cursor.line);
}

static void push_closer(struct doc *d, char c)
{
    int room = (int)(sizeof d->closers / sizeof d->closers[0]);

    if (d->closer_line != d->cursor.line)
        d->closer_count = 0;
    if (d->closer_count == room)
        memmove(d->closers, d->closers + 1, (size_t)--d->closer_count * sizeof d->closers[0]);
    d->closers[d->closer_count++] =
        (struct closer){c, text_len(&d->text, d->cursor.line) - d->cursor.off};
}

static char partner(uint32_t cp)
{
    switch (cp) {
    case '(': return ')';
    case '[': return ']';
    case '{': return '}';
    case '"': return '"';
    case '\'': return '\'';
    default: return '\0';
    }
}

/* Is a character in front of `off` made ordinary by a backslash? */
static bool escaped(const char *s, size_t off)
{
    size_t k = off;

    while (k > 0 && s[k - 1] == '\\')
        k--;
    return (off - k) & 1;
}

static bool wants_partner(const struct doc *d, struct pos a, struct pos b, uint32_t cp)
{
    const char *before = line_bytes(d, a.line), *behind = line_bytes(d, b.line);
    char next = b.off < text_len(&d->text, b.line) ? behind[b.off] : ' ';
    const struct language *lang = d->colours.syntax.lang;
    uint32_t last;
    size_t start;

    if (!d->autoclose || !partner(cp) || !strchr(" \t)]}", next) || next == '\0')
        return false;
    if (cp != '"' && cp != '\'')
        return true;
    if (!lang || lang->prose || escaped(before, a.off))
        return false;
    if (a.off == 0)
        return true;
    start = cluster_prev(before, a.off, a.off);
    return before[a.off - 1] != (char)cp &&
           !(utf8_decode(before + start, a.off - start, &last) && cp_is_word(last));
}

/* ---- typing -------------------------------------------------------------------------------- */

enum outcome doc_type(struct doc *d, uint32_t cp)
{
    char buf[8];
    size_t n = utf8_encode(cp, buf), len = n;
    struct pos a, b;
    bool selected = doc_selection(d, &a, &b), pair;

    if (n == 0)
        return NOTHING;
    if (closer_here(d) && (uint32_t)(unsigned char)d->closers[d->closer_count - 1].c == cp &&
        !((cp == '"' || cp == '\'') && escaped(line_bytes(d, a.line), a.off))) {
        begin(d, STEP_TYPING);
        d->closer_count--;
        end(d, (struct pos){a.line, a.off + 1});
        return DID;
    }
    pair = wants_partner(d, a, b, cp);
    if (pair)
        buf[len++] = partner(cp);
    begin(d, STEP_TYPING);
    if (!change(d, a, b, buf, len))
        return NO_MEMORY;
    if (selected)
        d->closer_count = 0;
    d->cursor = (struct pos){a.line, a.off + n};
    if (pair) {
        push_closer(d, partner(cp));
        d->closer_line = a.line;
    }
    end(d, d->cursor);
    return DID;
}

/* The step has been begun by the caller. */
static enum outcome insert_begun(struct doc *d, enum step_kind kind, const char *s, size_t n)
{
    struct pos a, b, stop;

    if (doc_selection(d, &a, &b))
        d->closer_count = 0;
    if (!change(d, a, b, s, n))
        return NO_MEMORY;
    stop = pos_after(a, s, n);
    d->closer_line = stop.line; /* what is behind the cursor has come along */
    if (kind != STEP_TYPING)
        d->closer_count = 0;
    end(d, stop);
    return DID;
}

static enum outcome insert(struct doc *d, enum step_kind kind, const char *s, size_t n)
{
    struct pos a, b;

    if (n == 0 && !doc_selection(d, &a, &b))
        return NOTHING;
    begin(d, kind);
    return insert_begun(d, kind, s, n);
}

/* Enter at the end of a line with another line end than most: this line keeps its own, and the new
 * one gets the usual one. */
static enum outcome enter_behind(struct doc *d, struct pos p, char *s, size_t blanks)
{
    const char *newline = doc_newline(d);
    size_t n = strlen(newline);

    memcpy(s + blanks, newline, n);
    begin(d, STEP_TYPING);
    p = (struct pos){p.line + 1, 0};
    if (!change(d, p, p, s, blanks + n))
        return NO_MEMORY;
    d->closer_count = 0;
    end(d, (struct pos){p.line, blanks});
    return DID;
}

/* Does the line end differ from the one that new lines get? */
static bool other_line_end(const struct doc *d, size_t line)
{
    const struct line *l = text_line(&d->text, line);

    if (line + 1 == d->text.count)
        return d->tail == (d->crlf ? TAIL_LF : TAIL_CRLF);
    return (l->len - text_len(&d->text, line) == 2) != d->crlf;
}

enum outcome doc_enter(struct doc *d)
{
    struct pos a, b;
    const char *line, *newline = doc_newline(d);
    size_t blanks = 0, head;
    bool selected = doc_selection(d, &a, &b), last = a.line + 1 == d->text.count;
    enum outcome result;
    char *s;
    int tail = d->tail;

    if (!selected && a.off == text_len(&d->text, a.line) && other_line_end(d, a.line)) {
        if (!last)
            newline = "";
        else
            newline = d->crlf ? "\n" : "\r\n";
    } else {
        last = false;
    }
    head = strlen(newline);
    line = line_bytes(d, a.line);
    while (blanks < a.off && (line[blanks] == ' ' || line[blanks] == '\t'))
        blanks++;
    s = mem_alloc(head + blanks + 2);
    if (!s)
        return NO_MEMORY;
    memcpy(s, newline, head);
    memcpy(s + head, line, blanks);
    if (head == 0) {
        result = enter_behind(d, a, s, blanks);
    } else {
        begin(d, STEP_TYPING);
        if (last)
            d->tail = d->crlf ? TAIL_CRLF : TAIL_LF;
        result = insert_begun(d, STEP_TYPING, s, head + blanks);
        if (result != DID)
            d->tail = tail;
    }
    mem_free(s);
    return result;
}

/* Changes the indentation of all lines of the selection, or of the current line. */
static enum outcome shift_lines(struct doc *d, bool more)
{
    char blanks[16];
    struct pos a, b, ends[2] = {d->anchor, d->cursor};
    bool selected = doc_selection(d, &a, &b);
    size_t last = b.line, i, step = 1;
    int k;

    if (last > a.line && b.off == 0)
        last--;
    memset(blanks, ' ', sizeof blanks);
    if (more && d->spaces)
        step = (size_t)d->tab_width;
    else if (more)
        blanks[0] = '\t';
    doc_step_begin(d);
    for (i = a.line; i <= last; i++) {
        const char *s = line_bytes(d, i);
        size_t len = text_len(&d->text, i), less = 0;
        struct pos from = {i, 0};
        if (more && len == 0)
            continue;
        if (!more) {
            if (len && s[0] == '\t')
                less = 1;
            else
                while (less < len && less < (size_t)d->tab_width && s[less] == ' ')
                    less++;
            if (less == 0)
                continue;
        }
        if (!doc_step_change(d, from, (struct pos){i, less}, blanks, more ? step : 0)) {
            doc_step_abort(d);
            return NO_MEMORY;
        }
        for (k = 0; k < 2; k++) {
            if (ends[k].line != i)
                continue;
            if (more)
                ends[k].off += ends[k].off ? step : 0;
            else
                ends[k].off -= ends[k].off < less ? ends[k].off : less;
        }
    }
    if (d->history.fresh)
        return NOTHING;
    d->closer_count = 0;
    end(d, ends[1]);
    d->anchor = ends[0];
    d->selecting = selected;
    return DID;
}

enum outcome doc_tab(struct doc *d)
{
    char blanks[16];
    struct pos a, b;

    if (doc_selection(d, &a, &b))
        return shift_lines(d, true);
    if (!d->spaces)
        return insert(d, STEP_TYPING, "\t", 1);
    memset(blanks, ' ', sizeof blanks);
    return insert(d, STEP_TYPING, blanks,
                  (size_t)d->tab_width - doc_column(d, a) % (size_t)d->tab_width);
}

enum outcome doc_untab(struct doc *d)
{
    return shift_lines(d, false);
}

/* ---- deleting ------------------------------------------------------------------------------ */

static enum outcome erase(struct doc *d, enum step_kind kind, struct pos a, struct pos b)
{
    begin(d, kind);
    if (!change(d, a, b, "", 0))
        return NO_MEMORY;
    d->closer_line = a.line;
    end(d, a);
    return DID;
}

enum outcome doc_backspace(struct doc *d)
{
    struct pos a, b;
    const char *s;

    if (doc_selection(d, &a, &b)) {
        d->closer_count = 0;
        return erase(d, STEP_OTHER, a, b);
    }
    if (a.off == 0) {
        if (a.line == 0)
            return NOTHING;
        a = (struct pos){a.line - 1, text_len(&d->text, a.line - 1)};
        return erase(d, STEP_ERASING, a, b);
    }
    s = line_bytes(d, a.line);
    a.off = cluster_prev(s, text_len(&d->text, a.line), a.off);
    if (closer_here(d) && b.off - a.off == 1 &&
        partner((unsigned char)s[a.off]) == d->closers[d->closer_count - 1].c)
        b.off++;
    return erase(d, STEP_ERASING, a, b);
}

enum outcome doc_delete(struct doc *d)
{
    struct pos a, b;
    size_t len;

    if (doc_selection(d, &a, &b)) {
        d->closer_count = 0;
        return erase(d, STEP_OTHER, a, b);
    }
    len = text_len(&d->text, a.line);
    if (a.off < len)
        b.off += cluster_at(line_bytes(d, a.line), len, a.off, 0, 8).len;
    else if (a.line + 1 < d->text.count)
        b = (struct pos){a.line + 1, 0};
    else
        return NOTHING;
    return erase(d, STEP_ERASING, a, b);
}

/* ---- text from outside and the clipboard --------------------------------------------------- */

enum outcome doc_insert_foreign(struct doc *d, const char *s, size_t n, bool typed)
{
    const char *newline = doc_newline(d);
    size_t head = strlen(newline), i, out = 0, room = 0;
    enum outcome result;
    char *clean = NULL;
    int pass;

    /* The first pass counts, the second one writes. */
    for (pass = 0; pass < 2; pass++) {
        for (i = 0, out = 0; i < n; i++) {
            unsigned char c = (unsigned char)s[i], next = i + 1 < n ? (unsigned char)s[i + 1] : 0;
            if (c == '\r' || c == '\n') {
                i += c == '\r' && next == '\n';
                if (clean)
                    memcpy(clean + out, newline, head);
                out += head;
            } else if (c == 0xc2 && next >= 0x80 && next < 0xa0) {
                i++;
            } else if ((c >= 0x20 && c != 0x7f) || c == '\t') {
                if (clean)
                    clean[out] = (char)c;
                out++;
            }
        }
        if (pass == 0) {
            if (out == 0)
                return NOTHING;
            room = out;
            clean = mem_alloc(room);
            if (!clean)
                return NO_MEMORY;
        }
    }
    result = insert(d, typed ? STEP_TYPING : STEP_OTHER, clean, out);
    mem_free(clean);
    return result;
}

enum outcome doc_insert_raw(struct doc *d, const char *s, size_t n)
{
    return insert(d, STEP_OTHER, s, n);
}

void doc_select_all(struct doc *d)
{
    d->anchor = (struct pos){0, 0};
    d->cursor = text_end(&d->text);
    d->column = doc_column(d, d->cursor);
    d->selecting = true;
    d->closer_count = 0;
    d->history.sealed = true;
}

enum outcome doc_copy(struct doc *d)
{
    struct pos a, b;
    bool selected = doc_selection(d, &a, &b), last = false;
    const char *newline = doc_newline(d);
    size_t n, head = 0;
    char *clip;

    if (!selected) {
        last = a.line + 1 == d->text.count;
        a.off = 0;
        b = last ? text_end(&d->text) : (struct pos){a.line + 1, 0};
        head = last ? strlen(newline) : 0;
    }
    n = text_span(&d->text, a, b);
    clip = mem_alloc(n + head);
    if (!clip)
        return NO_MEMORY;
    text_copy(&d->text, a, b, clip);
    memcpy(clip + n, newline, head);
    mem_free(d->clip);
    d->clip = clip;
    d->clip_len = n + head;
    return DID;
}

enum outcome doc_cut(struct doc *d)
{
    struct pos a, b;
    bool selected = doc_selection(d, &a, &b);
    enum outcome result;

    if (!selected && d->text.count == 1 && text_len(&d->text, 0) == 0)
        return NOTHING;
    result = doc_copy(d);
    if (result != DID)
        return result;
    d->closer_count = 0;
    if (selected)
        return erase(d, STEP_OTHER, a, b);
    if (a.line + 1 < d->text.count)
        return erase(d, STEP_OTHER, (struct pos){a.line, 0}, (struct pos){a.line + 1, 0});
    if (a.line == 0)
        return erase(d, STEP_OTHER, (struct pos){0, 0}, text_end(&d->text));
    a = (struct pos){a.line - 1, text_len(&d->text, a.line - 1)};
    begin(d, STEP_OTHER);
    if (!change(d, a, text_end(&d->text), "", 0))
        return NO_MEMORY;
    end(d, (struct pos){a.line, 0});
    return DID;
}

enum outcome doc_paste(struct doc *d)
{
    return d->clip_len ? doc_insert_raw(d, d->clip, d->clip_len) : NOTHING;
}
