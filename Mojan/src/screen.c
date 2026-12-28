#include "screen.h"

#include "mem.h"
#include "utf8.h"

#include <string.h>

/* ---- memory ---------------------------------------------------------------------------------- */

bool screen_resize(struct screen *s, int rows, int cols)
{
    rows = rows < 1 ? 1 : rows > SCREEN_ROWS_MAX ? SCREEN_ROWS_MAX : rows;
    cols = cols < 1 ? 1 : cols > SCREEN_COLS_MAX ? SCREEN_COLS_MAX : cols;
    if (!mem_reserve(&s->cells, &s->cell_room, (size_t)rows * (size_t)cols, sizeof *s->cells))
        return false;
    s->rows = rows;
    s->cols = cols;
    return true;
}

void screen_free(struct screen *s)
{
    mem_free(s->cells);
    mem_free(s->pool);
    mem_free(s->faces);
    memset(s, 0, sizeof *s);
}

/* ---- drawing --------------------------------------------------------------------------------- */

static struct cell *cell_at(const struct screen *s, int row, int col)
{
    return &s->cells[(size_t)row * (size_t)s->cols + (size_t)col];
}

static void fill(struct screen *s, int row, int from, int to, enum face face, enum mark mark)
{
    for (; from < to; from++)
        *cell_at(s, row, from) = (struct cell){' ', 1, (uint8_t)face, (uint8_t)mark};
}

/* The marks of a character are kept up to this many bytes; hundreds of them on one letter are
 * no text any more. */
#define CLUSTER_BYTES 40

static uint32_t glyph_of(struct screen *s, const char *bytes, const struct cluster *c)
{
    size_t n = c->len;
    uint32_t at;

    if (n <= 4) {
        uint32_t cp;
        if (utf8_decode(bytes, n, &cp) == n)
            return cp;
    }
    if (n > CLUSTER_BYTES) {
        n = CLUSTER_BYTES;
        while (n > 0 && ((unsigned char)bytes[n] & 0xc0) == 0x80)
            n--;
    }
    if (s->pool_len > GLYPH_POOL / 2 ||
        !mem_reserve(&s->pool, &s->pool_room, s->pool_len + n + 1, 1))
        return c->cp;
    at = (uint32_t)s->pool_len;
    s->pool[at] = (char)n;
    memcpy(s->pool + at + 1, bytes, n);
    s->pool_len += n + 1;
    return GLYPH_POOL | at;
}

/* Draws a cluster whose first column is `at`, as far as it lies in the columns [0, end) of the
 * row. `at` may be negative. */
static void draw_cluster(struct screen *s, int row, long at, int end, const char *bytes,
                         const struct cluster *c, enum face face, enum mark mark)
{
    char label[16] = "";
    long k;

    if (c->kind == CLUSTER_TEXT) {
        if (at >= 0 && at + c->width <= end) {
            *cell_at(s, row, (int)at) = (struct cell){glyph_of(s, bytes, c), (uint8_t)c->width,
                                                      (uint8_t)face, (uint8_t)mark};
            if (c->width == 2)
                *cell_at(s, row, (int)at + 1) =
                    (struct cell){' ', 0, (uint8_t)face, (uint8_t)mark};
            return;
        }
    } else if (c->kind != CLUSTER_TAB) {
        cluster_label(c, label);
        face = FACE_SPECIAL;
    }
    /* Tabs, labels, and the half of a wide character. */
    for (k = 0; k < c->width; k++)
        if (at + k >= 0 && at + k < end)
            *cell_at(s, row, (int)(at + k)) = (struct cell){
                label[0] ? (unsigned char)label[k] : ' ', 1, (uint8_t)face, (uint8_t)mark};
}

/* Text from outside, such as a file name, starting at column `col`; returns the column behind. */
static int draw_text(struct screen *s, int row, int col, int end, const char *text, size_t n,
                     enum face face)
{
    size_t i = 0;
    long at = col;

    while (i < n && at < end) {
        struct cluster c = cluster_at(text, n, i, 0, 1);
        draw_cluster(s, row, at, end, text + i, &c, face, MARK_NONE);
        at += c.width;
        i += c.len;
    }
    return at < end ? (int)at : end;
}

static int draw_string(struct screen *s, int row, int col, int end, const char *text,
                       enum face face)
{
    return draw_text(s, row, col, end, text, strlen(text), face);
}

static void draw_line(struct screen *s, struct editor *e, int row, size_t line)
{
    struct doc *d = &e->doc;
    size_t n = text_len(&d->text, line), i = 0, col = 0, left = e->left;
    const char *bytes = n ? text_line(&d->text, line)->s : "";
    bool coloured = d->colours.syntax.lang && n <= HIGHLIGHT_LINE_LIMIT, more;
    struct find_place place = {0, 0};
    size_t match_end = 0, next = 0;
    bool matches = e->marks && e->finder.len;
    struct pos a, b;
    bool selected = doc_selection(d, &a, &b);
    size_t right = left + (size_t)s->cols;

    if (coloured) {
        coloured = mem_reserve(&s->faces, &s->faces_room, n, 1);
        if (coloured)
            highlight_line(&d->colours, &d->text, line, s->faces);
    }
    matches = matches && finder_next(&e->finder, bytes, n, &place, &next);
    while (i < n && col < right) {
        struct cluster c = cluster_at(bytes, n, i, col, d->tab_width);
        while (matches && next <= i) {
            /* Overlapping matches look like one. */
            match_end = next + e->finder.len;
            matches = finder_next(&e->finder, bytes, n, &place, &next);
        }
        if (col + (size_t)c.width > left) {
            struct pos p = {line, i};
            enum mark mark = MARK_NONE;
            if (selected && pos_compare(p, a) >= 0 && pos_compare(p, b) < 0)
                mark = MARK_SELECTED;
            if (i < match_end)
                mark = MARK_MATCH;
            if (e->marks && e->match_found && e->match.line == line && i >= e->match.off &&
                i < e->match.off + e->finder.len)
                mark = MARK_CURRENT;
            draw_cluster(s, row, (long)col - (long)left, s->cols, bytes + i, &c,
                         coloured ? (enum face)s->faces[i] : FACE_TEXT, mark);
        }
        col += (size_t)c.width;
        i += c.len;
    }
    more = i < n || col > right;
    if (selected && i >= n && a.line <= line && line < b.line && col >= left && col < right)
        /* The line end is part of the selection. */
        cell_at(s, row, (int)(col - left))->mark = MARK_SELECTED;
    if (s->cols >= 4) {
        if (left > 0 && n > 0)
            *cell_at(s, row, 0) = (struct cell){'<', 1, FACE_EDGE, MARK_NONE};
        if (more)
            *cell_at(s, row, s->cols - 1) = (struct cell){'>', 1, FACE_EDGE, MARK_NONE};
        /* The other half of a wide character that was cut by one of these signs. */
        if (s->cols > 1 && cell_at(s, row, 1)->width == 0 && left > 0)
            *cell_at(s, row, 1) = (struct cell){' ', 1, FACE_EDGE, MARK_NONE};
        if (more && cell_at(s, row, s->cols - 2)->width == 2)
            *cell_at(s, row, s->cols - 2) = (struct cell){' ', 1, FACE_EDGE, MARK_NONE};
    }
}

static void draw_help(struct screen *s, const struct editor *e, int rows)
{
    int columns = editor_help_columns(e), col_width = s->cols / columns;
    int row, column, key_width = col_width < 50 ? 17 : 24;
    size_t last = editor_help_last(e), i = e->help_top < last ? e->help_top : last;

    for (column = 0; column < columns; column++)
        for (row = 0; row < rows; row++) {
            char keys[64];
            const char *text;
            int col = column * col_width, end = col + col_width - (column + 1 < columns), at;
            if (!editor_help(i, keys, &text))
                return;
            i++;
            at = draw_string(s, row, col, end, keys, FACE_KEYWORD) + 2;
            if (at < col + key_width)
                at = col + key_width;
            draw_string(s, row, at < end ? at : end, end, text, FACE_TEXT);
        }
}

static void draw_status(struct screen *s, const struct editor *e, int row)
{
    const struct language *lang = e->doc.colours.syntax.lang;
    const char *name = e->name ? e->name : "[no name]";
    char place[80], flags[80];
    size_t n = strlen(name), i, width, columns = (size_t)s->cols;
    size_t place_width, flags_width, room;
    int col = 0;

    fill(s, row, 0, s->cols, FACE_STATUS, MARK_NONE);
    snprintf(place, sizeof place, " Line %zu, Col %zu", e->doc.cursor.line + 1,
             doc_column(&e->doc, e->doc.cursor) + 1);
    snprintf(flags, sizeof flags, "%s%s%s%s%s", doc_changed(&e->doc) ? " *" : "",
             e->options.read_only || e->is_protected ? "  read-only" : "",
             e->doc.crlf ? "  CRLF" : "", lang ? "  " : "", lang ? lang->title : "");
    place_width = strlen(place);
    flags_width = strlen(flags);
    if (place_width >= columns) {
        draw_string(s, row, 0, s->cols, place + 1, FACE_STATUS);
        return;
    }
    if (flags_width + place_width > columns)
        flags_width = 0;
    room = columns - place_width - flags_width;
    width = column_of(name, n, n, 1);
    i = 0;
    if (width > room) {
        /* The last part of a long name tells most. */
        size_t dots = room > 3 ? 3 : room;
        while (i < n && width > room - dots) {
            struct cluster c = cluster_at(name, n, i, 0, 1);
            width -= (size_t)c.width;
            i += c.len;
        }
        col = draw_text(s, row, 0, s->cols, "...", dots, FACE_STATUS);
    }
    col = draw_text(s, row, col, s->cols, name + i, n - i, FACE_STATUS);
    if (flags_width)
        draw_string(s, row, col, s->cols, flags, FACE_STATUS);
    draw_string(s, row, s->cols - (int)place_width, s->cols, place, FACE_STATUS);
}

/* The question, the input as far as it fits, and a note behind it. */
static void draw_input(struct screen *s, const struct editor *e, int row)
{
    const struct input *in = &e->input;
    const char *label = editor_label(e);
    int label_width = (int)strlen(label), room, note_width, end = s->cols;
    size_t at, first = 0, i, col = 0;
    char note[96] = "";

    if (e->question == ASK_FIND)
        editor_find_note(e, note);
    note_width = note[0] ? (int)strlen(note) + 2 : 0;
    if (label_width + 10 > s->cols)
        label_width = s->cols > 20 ? s->cols - 10 : s->cols / 2;
    draw_string(s, row, 0, label_width, label, FACE_MESSAGE);
    if (label_width + 10 + note_width <= s->cols) {
        draw_string(s, row, s->cols - note_width + 2, s->cols, note, FACE_COMMENT);
        end = s->cols - note_width;
    }
    room = end - label_width;
    at = column_of(in->s, in->len, in->at, 1);
    if (at >= (size_t)room)
        first = at - (size_t)room + 1;
    for (i = 0; i < in->len && col < first + (size_t)room;) {
        struct cluster c = cluster_at(in->s, in->len, i, 0, 1);
        long to = (long)label_width + (long)col - (long)first;
        if (to >= label_width)
            draw_cluster(s, row, to, end, in->s + i, &c, FACE_TEXT, MARK_NONE);
        col += (size_t)c.width;
        i += c.len;
    }
    s->cursor_row = row;
    s->cursor_col = label_width + (int)(at - first);
}

/* A message that is too long loses its middle if it names a file, because then it ends with a
 * reason or with numbers. */
static void draw_message(struct screen *s, const char *text, int row)
{
    size_t n = strlen(text), width = column_of(text, n, n, 1), room = (size_t)s->cols, i = 0;
    int col = 0;

    if (width > room && room >= 12 && strstr(text, ": ")) {
        size_t front = offset_of(text, n, room / 3, 1);
        col = draw_text(s, row, 0, s->cols, text, front, FACE_MESSAGE);
        col = draw_string(s, row, col, s->cols, "...", FACE_MESSAGE);
        while (i < n && width - column_of(text, i, i, 1) > room - (size_t)col)
            i += cluster_at(text, n, i, 0, 1).len;
    }
    draw_text(s, row, col, s->cols, text + i, n - i, FACE_MESSAGE);
}

static void draw_message_row(struct screen *s, const struct editor *e, int row)
{
    fill(s, row, 0, s->cols, FACE_TEXT, MARK_NONE);
    if (ASK_WITH_TEXT(e->question)) {
        draw_input(s, e, row);
    } else if (e->question) {
        s->cursor_row = row;
        s->cursor_col = draw_string(s, row, 0, s->cols, e->ask, FACE_MESSAGE);
        if (s->cursor_col >= s->cols)
            s->cursor_col = s->cols - 1;
    } else {
        draw_message(s, e->message, row);
    }
}

static void draw_welcome(struct screen *s, int rows)
{
    static const char *const lines[] = {"mojan " MOJAN_VERSION, "a small text editor"};
    int i;

    for (i = 0; i < 2; i++) {
        int width = (int)strlen(lines[i]), row = rows / 3 + i;
        if (width <= s->cols && row > 0 && row < rows)
            draw_string(s, row, (s->cols - width) / 2, s->cols, lines[i], FACE_BELOW);
    }
}

void screen_draw(struct screen *s, struct editor *e)
{
    int rows = editor_text_rows(e), row;
    size_t line, col;

    s->pool_len = 0;
    if (rows > s->rows)
        rows = s->rows;
    for (row = 0; row < s->rows; row++)
        fill(s, row, 0, s->cols, FACE_TEXT, MARK_NONE);
    if (e->help) {
        draw_help(s, e, rows);
        s->cursor_row = s->cursor_col = 0;
        if (s->rows >= 3) {
            draw_status(s, e, s->rows - 2);
            draw_string(s, s->rows - 1, 0, s->cols,
                        editor_help_last(e) ? "Down shows more, other keys go back to the text"
                                            : "Any key goes back to the text",
                        FACE_MESSAGE);
        }
        return;
    }
    for (row = 0; row < rows; row++) {
        line = e->top + (size_t)row;
        if (line < e->doc.text.count)
            draw_line(s, e, row, line);
        else
            *cell_at(s, row, 0) = (struct cell){'~', 1, FACE_BELOW, MARK_NONE};
    }
    if (!e->name && e->doc.text.count == 1 && e->doc.text.bytes == 0 && !doc_changed(&e->doc))
        draw_welcome(s, rows);
    col = doc_column(&e->doc, e->doc.cursor);
    s->cursor_row = (int)(e->doc.cursor.line - e->top);
    s->cursor_col = col - e->left < (size_t)s->cols ? (int)(col - e->left) : s->cols - 1;
    if (s->rows >= 3) {
        draw_status(s, e, s->rows - 2);
        draw_message_row(s, e, s->rows - 1);
    } else if (e->question) {
        draw_message_row(s, e, s->rows - 1);
    }
    if (s->cursor_row >= s->rows)
        s->cursor_row = s->rows - 1;
}

/* ---- pictures as text ------------------------------------------------------------------------ */

static size_t glyph_bytes(const struct screen *s, uint32_t glyph, char buf[4], const char **out)
{
    if (glyph & GLYPH_POOL) {
        const char *entry = s->pool + (glyph & ~GLYPH_POOL);
        *out = entry + 1;
        return (unsigned char)entry[0];
    }
    *out = buf;
    return utf8_encode(glyph, buf);
}

bool screen_print_text(const struct screen *s, FILE *file)
{
    int row, col, last;

    for (row = 0; row < s->rows; row++) {
        for (last = s->cols; last > 0 && cell_at(s, row, last - 1)->glyph == ' ' &&
                             cell_at(s, row, last - 1)->width == 1;
             last--)
            ;
        for (col = 0; col < last; col++) {
            const struct cell *c = cell_at(s, row, col);
            char buf[4];
            const char *bytes;
            size_t n = glyph_bytes(s, c->glyph, buf, &bytes);
            if (c->width)
                fwrite(bytes, 1, n, file);
        }
        fputc('\n', file);
    }
    return !ferror(file);
}

bool screen_print_colours(const struct screen *s, FILE *file)
{
    static const char letters[FACE_COUNT + 1] = ".ktnsecphfdx>~#:";
    int row, col;

    for (row = 0; row < s->rows; row++) {
        for (col = 0; col < s->cols; col++) {
            const struct cell *c = cell_at(s, row, col);
            char letter = letters[c->face];
            if (c->mark == MARK_SELECTED)
                letter = 'S';
            else if (c->mark == MARK_MATCH)
                letter = 'M';
            else if (c->mark == MARK_CURRENT)
                letter = 'C';
            fputc(letter, file);
        }
        fputc('\n', file);
    }
    return !ferror(file);
}

/* ---- pictures for the terminal --------------------------------------------------------------- */

void output_add(struct output *o, const char *s, size_t n)
{
    if (o->failed || !mem_reserve(&o->s, &o->room, o->len + n, 1)) {
        o->failed = true;
        return;
    }
    memcpy(o->s + o->len, s, n);
    o->len += n;
}

static void add_string(struct output *o, const char *s)
{
    output_add(o, s, strlen(s));
}

struct colour {
    uint8_t basic;         /* of the 8 colours that every terminal has */
    uint8_t palette;       /* of the 256 colours */
    uint8_t red, green, blue;
    uint8_t style;         /* 1 bold, 3 italic, 4 underlined */
};

/* Of medium brightness, so that they can be read on black and on white. */
static const struct colour colours[FACE_COUNT] = {
    [FACE_KEYWORD] = {35, 133, 176, 82, 176, 0},   [FACE_TYPE] = {36, 31, 0, 131, 163, 0},
    [FACE_NUMBER] = {31, 167, 212, 84, 84, 0},     [FACE_STRING] = {32, 65, 60, 136, 60, 0},
    [FACE_ESCAPE] = {33, 130, 168, 112, 0, 0},     [FACE_COMMENT] = {34, 243, 118, 118, 118, 0},
    [FACE_PREPROCESSOR] = {35, 98, 128, 100, 210, 0}, [FACE_HEADER] = {32, 65, 60, 136, 60, 0},
    [FACE_FUNCTION] = {34, 68, 64, 122, 200, 0},   [FACE_HEADING] = {35, 133, 176, 82, 176, 1},
    [FACE_SPECIAL] = {31, 167, 212, 84, 84, 4},    [FACE_EDGE] = {34, 68, 64, 122, 200, 1},
    [FACE_BELOW] = {34, 68, 64, 122, 200, 0},
};

const char *screen_look(enum colour_mode mode, enum face face, enum mark mark, char out[64])
{
    const struct colour *c = &colours[face];
    size_t n = 1;

    /* Every look starts from nothing, so that it does not matter what was there before. */
    out[0] = '0';
    out[1] = '\0';
    if (face == FACE_STATUS)
        return strcpy(out, "0;7");
    if (mark != MARK_NONE) {
        if (mode == COLOUR_NEVER || mark == MARK_SELECTED)
            return strcpy(out, mark == MARK_CURRENT ? "0;1;4;7" : "0;7");
        if (mode == COLOUR_16)
            return strcpy(out, mark == MARK_CURRENT ? "0;30;42" : "0;30;43");
        return strcpy(out, mark == MARK_CURRENT ? "0;38;5;16;48;5;114" : "0;38;5;16;48;5;221");
    }
    if (mode == COLOUR_NEVER)
        return face == FACE_SPECIAL ? strcpy(out, "0;4") : out;
    if (c->style)
        n += (size_t)snprintf(out + n, 64 - n, ";%d", c->style);
    if (c->basic) {
        if (mode == COLOUR_16)
            snprintf(out + n, 64 - n, ";%d", c->basic);
        else if (mode == COLOUR_256)
            snprintf(out + n, 64 - n, ";38;5;%d", c->palette);
        else
            snprintf(out + n, 64 - n, ";38;2;%d;%d;%d", c->red, c->green, c->blue);
    }
    return out;
}

static bool same_cell(const struct screen *a, const struct cell *x, const struct screen *b,
                      const struct cell *y)
{
    if (x->width != y->width || x->face != y->face || x->mark != y->mark)
        return false;
    if ((x->glyph & GLYPH_POOL) && (y->glyph & GLYPH_POOL)) {
        const char *p = a->pool + (x->glyph & ~GLYPH_POOL), *q = b->pool + (y->glyph & ~GLYPH_POOL);
        return p[0] == q[0] && memcmp(p + 1, q + 1, (unsigned char)p[0]) == 0;
    }
    return x->glyph == y->glyph;
}

/* Terminals do not agree on the width of these: emoji, joined characters, rare scripts. */
static bool uncertain(uint32_t glyph)
{
    return (glyph & GLYPH_POOL) || (glyph >= 0x2300 && glyph < 0x3000) || glyph >= 0xe000 ||
           (glyph >= 0x500 && glyph < 0x1e00);
}

/* One column, and only accents behind the character that every terminal knows (U+0300 to U+036F). */
static bool plain_accents(const struct cell *c, const char *bytes, size_t n)
{
    uint32_t cp;
    size_t i = utf8_decode(bytes, n, &cp);

    if (!(c->glyph & GLYPH_POOL) || c->width != 1)
        return false;
    for (; i < n; i += 2)
        if (bytes[i] != '\xcc' && bytes[i] != '\xcd')
            return false;
    return true;
}

static void go_to(struct output *o, int row, int col)
{
    char buf[32];

    output_add(o, buf, (size_t)snprintf(buf, sizeof buf, "\033[%d;%dH", row + 1, col + 1));
}

/* First column of the row from which on there is nothing to see. */
static int blank_tail(const struct screen *s, int row)
{
    int col = s->cols;

    while (col > 0) {
        const struct cell *c = cell_at(s, row, col - 1);
        if (c->glyph != ' ' || c->width != 1 || c->face != FACE_TEXT || c->mark)
            break;
        col--;
    }
    return col;
}

void screen_update(struct output *o, const struct screen *old, const struct screen *fresh,
                   enum colour_mode mode)
{
    static const struct cell blank = {' ', 1, FACE_TEXT, MARK_NONE};
    int row, col, at_row = -1, at_col = -1, look = -1;
    char numbers[64];

    if (old && (old->rows != fresh->rows || old->cols != fresh->cols))
        old = NULL;
    add_string(o, "\033[?25l"); /* no cursor that jumps around */
    if (!old)
        add_string(o, "\033[0m\033[2J");
    for (row = 0; row < fresh->rows; row++) {
        bool again = false; /* the character before may have covered this cell */
        int tail = blank_tail(fresh, row);
        for (col = 0; col < fresh->cols; col++) {
            const struct cell *c = cell_at(fresh, row, col);
            const struct cell *was = old ? cell_at(old, row, col) : &blank;
            char buf[4];
            const char *bytes;
            size_t n;
            int k = (int)c->face << 2 | (int)c->mark;

            if (c->width == 0)
                continue;
            if (!again && same_cell(old ? old : fresh, was, fresh, c))
                continue;
            again = false;
            if (at_row == row && at_col < col && col - at_col <= 4) {
                /* A few unchanged cells are cheaper to write again than to jump over. */
                int from = at_col;
                bool simple = true;
                for (; from < col; from++) {
                    const struct cell *g = cell_at(fresh, row, from);
                    simple = simple && g->width == 1 && g->glyph < 0x7f &&
                             ((int)g->face << 2 | (int)g->mark) == look;
                }
                for (; simple && at_col < col; at_col++) {
                    buf[0] = (char)cell_at(fresh, row, at_col)->glyph;
                    output_add(o, buf, 1);
                }
            }
            if (at_row != row || at_col != col)
                go_to(o, row, col);
            if (k != look) {
                char seq[80];
                snprintf(seq, sizeof seq, "\033[%sm",
                         screen_look(mode, (enum face)c->face, (enum mark)c->mark, numbers));
                add_string(o, seq);
                look = k;
            }
            if (col >= tail) {
                add_string(o, "\033[K");
                at_row = -1;
                break;
            }
            n = glyph_bytes(fresh, c->glyph, buf, &bytes);
            at_row = row;
            at_col = col + c->width;
            if (uncertain(c->glyph)) {
                if (c->width == 2) {
                    add_string(o, "  ");
                    go_to(o, row, col);
                }
                at_row = -1;
                again = true;
            }
            /* Without wrapping, the cursor of some terminals stays on the last column, and accents
             * would go to the character in front of it. */
            if (col + 1 == fresh->cols && plain_accents(c, bytes, n)) {
                add_string(o, "\033[?7h");
                output_add(o, bytes, n);
                add_string(o, "\033[?7l");
            } else {
                output_add(o, bytes, n);
            }
        }
    }
    if (look != 0)
        add_string(o, "\033[0m");
    go_to(o, fresh->cursor_row, fresh->cursor_col);
    add_string(o, "\033[?25h");
}
