/* A document: text, cursor, selection, undo and colours, without screen or keyboard. */
#ifndef MOJAN_DOC_H
#define MOJAN_DOC_H

#include "highlight.h"
#include "history.h"
#include "text.h"

/* What is written behind the last line. */
enum tail {
    TAIL_NONE, /* the file did not end with a line end, and neither will the new one */
    TAIL_LF,
    TAIL_CRLF,
    TAIL_NEW   /* the last line is new: it gets a line end unless it is empty */
};

enum outcome {
    DID,       /* done */
    NOTHING,   /* there was nothing to do; nothing changed */
    NO_MEMORY  /* not possible; nothing changed */
};

enum motion {
    MOVE_LEFT, MOVE_RIGHT, MOVE_UP, MOVE_DOWN, MOVE_WORD_LEFT, MOVE_WORD_RIGHT,
    MOVE_HOME, MOVE_LINE_END, MOVE_PAGE_UP, MOVE_PAGE_DOWN, MOVE_TEXT_START, MOVE_TEXT_END
};

struct closer {
    char c;
    size_t from_end; /* bytes between it and the end of the line, itself included */
};

struct doc {
    struct text text;
    struct history history;
    struct highlight colours;
    int tail;          /* enum tail */
    bool bom, crlf;    /* `crlf`: what new lines get */

    struct pos cursor, anchor;
    bool selecting;
    size_t column;     /* wanted by up and down */
    int64_t now;       /* clock of the owner, milliseconds */
    uint64_t version;  /* another number after every change of the text */

    int tab_width;
    bool spaces, autoclose;

    struct closer closers[64]; /* closing characters that were inserted automatically */
    int closer_count;
    size_t closer_line;

    char *clip;
    size_t clip_len;
};

bool doc_init(struct doc *d);
void doc_free(struct doc *d);
/* Replaces everything by the bytes of a file. `block` is taken over unless false is returned. */
bool doc_load(struct doc *d, char *block, size_t n);

bool doc_changed(const struct doc *d);
const char *doc_newline(const struct doc *d);
/* Bytes behind the last line in the file. */
const char *doc_tail(const struct doc *d);
/* Lines and bytes that a file with this document has. */
size_t doc_line_count(const struct doc *d);
size_t doc_byte_count(const struct doc *d);

size_t doc_column(const struct doc *d, struct pos p);
bool doc_selection(const struct doc *d, struct pos *a, struct pos *b);
void doc_unselect(struct doc *d);

void doc_move(struct doc *d, enum motion m, bool select, size_t page);
/* Moves to the character at or around `p`, which may lie outside of the text. */
void doc_go(struct doc *d, struct pos p);

enum outcome doc_type(struct doc *d, uint32_t cp);      /* with automatic closing */
enum outcome doc_enter(struct doc *d);                  /* with indentation */
enum outcome doc_tab(struct doc *d);
enum outcome doc_untab(struct doc *d);
enum outcome doc_backspace(struct doc *d);
enum outcome doc_delete(struct doc *d);
/* Inserts text that came from outside: line ends become those of the document, control
 * characters are removed. `typed` joins it with the typing before and after it. */
enum outcome doc_insert_foreign(struct doc *d, const char *s, size_t n, bool typed);
enum outcome doc_insert_raw(struct doc *d, const char *s, size_t n);

void doc_select_all(struct doc *d);
enum outcome doc_copy(struct doc *d);
enum outcome doc_cut(struct doc *d);
enum outcome doc_paste(struct doc *d);

enum outcome doc_undo(struct doc *d);
enum outcome doc_redo(struct doc *d);

/* One change as an own step: `n` bytes for the text from `a` to `b`. */
enum outcome doc_replace(struct doc *d, struct pos a, struct pos b, const char *s, size_t n);

/* Several changes that are undone together. When doc_step_change() fails, doc_step_abort() takes
 * back what has been done; it returns false if even that was not possible. */
void doc_step_begin(struct doc *d);
bool doc_step_change(struct doc *d, struct pos a, struct pos b, const char *s, size_t n);
void doc_step_end(struct doc *d);
bool doc_step_abort(struct doc *d);

#endif
