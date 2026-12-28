#include "vt.h"

#include "utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void clear(struct vt_cell *c, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        strcpy(c[i].text, " ");
        strcpy(c[i].look, "0");
    }
}

void vt_init(struct vt *t, int rows, int cols)
{
    memset(t, 0, sizeof *t);
    t->wrap = t->cursor = true;
    strcpy(t->look, "0");
    vt_resize(t, rows, cols);
}

void vt_free(struct vt *t)
{
    free(t->cells);
    free(t->saved);
}

static struct vt_cell *resized(struct vt_cell *old, int rows, int cols, int was_rows, int was_cols)
{
    struct vt_cell *new = malloc((size_t)rows * (size_t)cols * sizeof *new);
    int r, c;

    clear(new, (size_t)rows * (size_t)cols);
    for (r = 0; old && r < rows && r < was_rows; r++)
        for (c = 0; c < cols && c < was_cols; c++)
            new[r * cols + c] = old[r * was_cols + c];
    free(old);
    return new;
}

void vt_resize(struct vt *t, int rows, int cols)
{
    t->cells = resized(t->cells, rows, cols, t->rows, t->cols);
    t->saved = resized(t->saved, rows, cols, t->rows, t->cols);
    t->rows = rows;
    t->cols = cols;
    t->row = t->row < rows ? t->row : rows - 1;
    t->col = t->col < cols ? t->col : cols - 1;
}

static struct vt_cell *at(struct vt *t, int row, int col)
{
    return &t->cells[row * t->cols + col];
}

static void error(struct vt *t, const char *what)
{
    if (t->errors++ < 5)
        printf("terminal: %s at %d,%d: %.*s\n", what, t->row, t->col, (int)t->seq_len, t->seq);
}

static void write_char(struct vt *t, uint32_t cp, const char *s, size_t n)
{
    int width = cp_width(cp), k;
    struct vt_cell *c;

    if (width < 0) {
        error(t, "character without a picture");
        return;
    }
    if (width == 0) {
        /* Without wrapping the cursor does not leave the last column, as in tmux. */
        int col = !t->wrap && t->col == t->cols ? t->col - 1 : t->col;
        c = at(t, t->row, col > 0 ? col - 1 : 0);
        if (c->text[0] == '\0' && t->col > 1)
            c--;
        if (strlen(c->text) + n < sizeof c->text)
            strncat(c->text, s, n);
        return;
    }
    if (width == 2 && t->narrow_emoji && cp >= 0x1f000)
        width = 1;
    if (t->col + width > t->cols) {
        error(t, "character outside of the window");
        return;
    }
    for (k = 0; k < width; k++) {
        c = at(t, t->row, t->col + k);
        /* What is left of a wide character disappears. */
        if (k == 0 && c->text[0] == '\0' && t->col > 0)
            strcpy(c[-1].text, " ");
        if (k == width - 1 && t->col + width < t->cols && c[1].text[0] == '\0')
            strcpy(c[1].text, " ");
        strcpy(c->look, t->look);
        c->text[0] = '\0';
        if (k == 0)
            strncat(c->text, s, n);
    }
    t->col += width;
}

static void set_mode(struct vt *t, const char *seq, bool on)
{
    if (strcmp(seq, "?25") == 0) {
        t->cursor = on;
        t->pictures += on;
    } else if (strcmp(seq, "?7") == 0) {
        t->wrap = on;
    } else if (strcmp(seq, "?2004") == 0) {
        t->paste = on;
    } else if (strcmp(seq, "?1049") == 0) {
        if (on != t->other_screen) {
            struct vt_cell *swap = t->cells;
            if (on) {
                t->saved_row = t->row;
                t->saved_col = t->col;
            } else {
                t->row = t->saved_row < t->rows ? t->saved_row : t->rows - 1;
                t->col = t->saved_col < t->cols ? t->saved_col : t->cols - 1;
            }
            t->cells = t->saved;
            t->saved = swap;
            t->other_screen = on;
            if (on)
                clear(t->cells, (size_t)t->rows * (size_t)t->cols);
        }
    } else {
        error(t, "unknown mode");
    }
}

static void control(struct vt *t, char final)
{
    int row, col, i;

    t->seq[t->seq_len] = '\0';
    switch (final) {
    case 'H':
        if (sscanf(t->seq, "%d;%d", &row, &col) != 2 || row < 1 || col < 1) {
            error(t, "wrong position");
            return;
        }
        if ((row > t->rows || col > t->cols) && row != 999)
            error(t, "position outside of the window");
        t->row = row > t->rows ? t->rows - 1 : row - 1;
        t->col = col > t->cols ? t->cols - 1 : col - 1;
        break;
    case 'J':
        if (strcmp(t->seq, "2") != 0)
            error(t, "unknown sequence J");
        clear(t->cells, (size_t)t->rows * (size_t)t->cols);
        break;
    case 'K':
        if (t->seq_len)
            error(t, "unknown sequence K");
        if (strcmp(t->look, "0") != 0)
            error(t, "K with colours");
        for (i = t->col; i < t->cols; i++)
            clear(at(t, t->row, i), 1);
        break;
    case 'm':
        if (t->seq_len >= sizeof t->look || t->seq[0] != '0')
            error(t, "unknown look");
        else
            strcpy(t->look, t->seq);
        break;
    case 'h':
        set_mode(t, t->seq, true);
        break;
    case 'l':
        set_mode(t, t->seq, false);
        break;
    case 'n':
        if (strcmp(t->seq, "6") != 0)
            error(t, "unknown sequence n");
        t->questions++;
        break;
    default:
        error(t, "unknown sequence");
        break;
    }
}

void vt_feed(struct vt *t, const char *s, size_t n)
{
    size_t i;

    t->bytes += n;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp;
        if (t->state == VT_ESC) {
            t->state = c == '[' ? VT_CSI : c == ']' ? VT_OSC : VT_TEXT;
            t->seq_len = 0;
            if (t->state == VT_TEXT)
                error(t, "unknown sequence after Esc");
        } else if (t->state == VT_CSI) {
            if (c >= 0x40 && c <= 0x7e) {
                control(t, (char)c);
                t->state = VT_TEXT;
                t->seq_len = 0;
            } else if (c < 0x20 || t->seq_len + 1 == sizeof t->seq) {
                error(t, "broken sequence");
                t->state = VT_TEXT;
            } else {
                t->seq[t->seq_len++] = (char)c;
            }
        } else if (t->state == VT_OSC) {
            if (c == 7) {
                t->seq[t->seq_len] = '\0';
                snprintf(t->clip, sizeof t->clip, "%s", t->seq);
                t->state = VT_TEXT;
                t->seq_len = 0;
            } else if (t->seq_len + 1 < sizeof t->seq) {
                t->seq[t->seq_len++] = (char)c;
            }
        } else if (c == 0x1b) {
            t->state = VT_ESC;
            t->seq_len = 0;
        } else if (!t->other_screen && (c == '\r' || c == '\n')) {
            /* Only text after the end of the editor contains line ends. */
            if (c == '\r')
                t->col = 0;
            else if (t->row + 1 < t->rows)
                t->row++;
        } else if (c < 0x20 || c == 0x7f) {
            error(t, "control character");
        } else {
            /* Characters may arrive in pieces. */
            t->seq[t->seq_len++] = (char)c;
            if (utf8_decode(t->seq, t->seq_len, &cp) == t->seq_len) {
                t->seq[t->seq_len] = '\0';
                write_char(t, cp, t->seq, t->seq_len);
                t->seq_len = 0;
            } else if (t->seq_len == 4) {
                error(t, "invalid UTF-8");
                t->seq_len = 0;
            }
        }
    }
}

const char *vt_row(const struct vt *t, int row)
{
    static char rows[4][8192];
    static int turn;
    char *out = rows[turn = (turn + 1) % 4];
    size_t n = 0;
    int col;

    for (col = 0; col < t->cols && row < t->rows; col++) {
        const char *text = t->cells[row * t->cols + col].text;
        while (*text && n + 1 < sizeof rows[0])
            out[n++] = *text++;
    }
    while (n > 0 && out[n - 1] == ' ')
        n--;
    out[n] = '\0';
    return out;
}

const char *vt_look(const struct vt *t, int row, int col)
{
    return t->cells[row * t->cols + col].look;
}
