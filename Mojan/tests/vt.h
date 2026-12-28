/* A small terminal in memory that understands exactly what the editor is supposed to send. Everything
 * else counts as an error. */
#ifndef MOJAN_TEST_VT_H
#define MOJAN_TEST_VT_H

#include "platform.h"

struct vt_cell {
    char text[64]; /* UTF-8, with its combining marks; empty for the right half of a wide one */
    char look[40]; /* the numbers of the last "m" sequence */
};

struct vt {
    int rows, cols, row, col, saved_row, saved_col;
    struct vt_cell *cells, *saved; /* `saved` is the ordinary screen while the other one is shown */
    char look[40];
    bool other_screen, paste, wrap, cursor;
    bool narrow_emoji;    /* shows emoji in one column, as some terminals do */
    unsigned questions;   /* how often the position of the cursor was asked for */
    int errors;           /* unknown sequences, characters outside of the window */
    char clip[256];       /* what came with OSC 52 */
    size_t bytes, pictures; /* received in total, how often the cursor was shown again */
    char seq[256];
    size_t seq_len;
    enum { VT_TEXT, VT_ESC, VT_CSI, VT_OSC } state;
};

void vt_init(struct vt *t, int rows, int cols);
void vt_free(struct vt *t);
void vt_resize(struct vt *t, int rows, int cols);
void vt_feed(struct vt *t, const char *s, size_t n);
/* A row without the blanks at its end; valid until the fourth further call. */
const char *vt_row(const struct vt *t, int row);
const char *vt_look(const struct vt *t, int row, int col);

#endif
