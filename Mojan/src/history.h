/* Undo and redo.
 *
 * A step is what one key press of Ctrl+Z takes back. It is a list of changes, each of which
 * replaced some bytes at a place by others. Recording is split in two, so that a change of the
 * text happens only when the memory for its record is there: history_prepare() does everything
 * that can fail, history_commit() cannot fail. */
#ifndef MOJAN_HISTORY_H
#define MOJAN_HISTORY_H

#include "text.h"

struct change {
    struct pos at;
    size_t gone, came, room;
    char *bytes; /* the bytes that went, then the bytes that came */
};

enum step_kind { STEP_TYPING, STEP_ERASING, STEP_OTHER };

struct step {
    struct change *v;
    size_t count, room;
    size_t text;  /* memory for the bytes of all its changes */
    size_t bytes; /* all memory of the step, as it is counted in the history */
    struct pos before, after; /* cursor */
    int tail_before, tail_after;
    enum step_kind kind;
};

struct history {
    struct step *v;
    size_t count, room;
    size_t done;         /* steps before this one are in the text, the others can be redone */
    size_t saved;        /* value of `done` when the document was saved, SIZE_MAX if lost */
    size_t bytes, limit;
    bool sealed;         /* the next change starts a new step */
    int64_t last_time;
    /* between begin and end */
    bool fresh;          /* a new step is needed for the next change */
    enum step_kind kind;
    struct pos before;
    int tail_before;
    /* between prepare and commit */
    struct change spare;
    struct step spare_step;
    enum { JOIN_NOT, JOIN_BEHIND, JOIN_BEFORE } join;
};

#define HISTORY_LIMIT ((size_t)128 << 20)

void history_init(struct history *h, size_t limit);
void history_free(struct history *h);

/* `now` in milliseconds; a pause longer than three seconds ends a run of typing. */
void history_begin(struct history *h, enum step_kind kind, struct pos cursor, int tail, int64_t now);
/* Returns the place for the `gone` bytes that the change removes, or NULL without memory. */
char *history_prepare(struct history *h, struct pos at, struct pos to, size_t gone, size_t came);
void history_commit(struct history *h, struct pos at, size_t gone, const char *s, size_t came);
void history_cancel(struct history *h);
void history_end(struct history *h, struct pos cursor, int tail);
/* Forgets the last step, which has been taken back because it could not be completed. */
void history_drop_last(struct history *h);
void history_forget(struct history *h);

void history_mark_saved(struct history *h);
/* The file does not have this text any more, although it was saved. */
void history_mark_unsaved(struct history *h);
bool history_is_saved(const struct history *h);

#endif
