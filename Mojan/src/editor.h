/* What the keys do: commands, questions, messages, search, files. Nothing in here knows a
 * terminal; time comes from outside. */
#ifndef MOJAN_EDITOR_H
#define MOJAN_EDITOR_H

#include "doc.h"
#include "fileio.h"
#include "find.h"
#include "keys.h"

#define MOJAN_VERSION "1.0.0"

struct options {
    bool read_only;
    int tab_width;
    bool spaces;
    bool autoclose;
    bool osc52;
    bool syntax_given;              /* `syntax` is to be used whatever the name of the file is */
    const struct language *syntax;
};

enum question {
    ASK_NOTHING,
    /* answered with a line of text */
    ASK_NAME, ASK_LINE, ASK_FIND, ASK_REPLACE, ASK_WITH,
    /* answered with one key */
    ASK_QUIT, ASK_OVERWRITE, ASK_CHANGED, ASK_RISK, ASK_THIS_ONE
};
#define ASK_WITH_TEXT(q) ((q) >= ASK_NAME && (q) <= ASK_WITH)
#define ASK_KINDS (ASK_WITH + 1)
#define PAST_ANSWERS 30

struct answer {
    char *s;
    size_t len;
};

struct input {
    char *s;
    size_t len, room, at;
};

struct editor {
    struct doc doc;
    struct options options;
    char *name;                 /* NULL for a document without a name */
    struct file_look known;     /* the file when it was read or written */
    bool is_protected;          /* the user may not write to the file */

    int rows, cols;             /* of the window */
    size_t top, left;           /* first line and column that are shown */
    bool redraw;                /* something has changed since the last picture */
    bool finished;
    bool suspend;               /* the user wants to go back to the shell for a while */
    bool send_clip;             /* the clipboard of the terminal should get the copied text */

    char message[1200];
    int64_t message_time;
    bool message_read;          /* a key was pressed since; it goes after its minimum time */

    enum question question;
    struct input input;
    char ask[600];              /* text of a question that is answered with one key */
    struct answer past[ASK_KINDS][PAST_ANSWERS]; /* newest first */
    int past_at;                /* 0: the input is new */
    bool literal;               /* the next key is inserted as it is */
    bool help;
    size_t help_top;            /* first entry that is shown */

    int quit_presses;
    bool quit_after_save;
    char *pending_name;         /* waits for a yes */
    struct file_look pending_look;

    struct finder finder;
    bool finder_stale;          /* the input has changed since `finder` was made */
    int case_choice;            /* 0 by the capital letters, 1 exact, 2 any case */
    bool marks;                 /* matches are shown */
    bool match_found, match_wrapped;
    struct pos match, find_origin;
    size_t match_number, match_count;
    char *with;
    size_t with_len;
    struct pos replace_origin, replace_limit;
    bool replace_second_part, replace_has_limit;
    size_t replaced;
};

bool editor_init(struct editor *e, const struct options *options);
void editor_free(struct editor *e);
/* Opens a file, or makes an empty document with this name if there is none. */
bool editor_open(struct editor *e, const char *path, char reason[REASON_SIZE]);
/* Says that there is a rescued text for this file, if so. editor_open() does it as well. */
void editor_mention_rescued(struct editor *e);
/* Goes to a line and column that start at 1. False with a message if there is no such line. */
bool editor_go_to(struct editor *e, size_t line, size_t column);

void editor_event(struct editor *e, const struct event *event, int64_t now);
/* Text that came so fast that nobody typed it. False if it has to be given as single keys, because
 * something else than the text gets them. */
bool editor_burst(struct editor *e, const char *s, size_t n, int64_t now);
/* Lets time pass; returns the milliseconds until something happens by itself, or -1. */
int editor_tick(struct editor *e, int64_t now);
void editor_resize(struct editor *e, int rows, int cols);
void editor_say(struct editor *e, const char *format, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

/* Has to be called before drawing: finishes the search, scrolls to the cursor and finds the
 * colours. False if some colours are not right yet; another call goes on with them. */
bool editor_prepare(struct editor *e);
int editor_text_rows(const struct editor *e);
/* The text in front of the input. */
const char *editor_label(const struct editor *e);
/* "2 of 7" and the like behind the input; empty if there is nothing to say. */
void editor_find_note(const struct editor *e, char out[96]);
struct content editor_content(const struct editor *e);

/* Reads "12" or "12:5"; `column` is 0 if none is given. Too large numbers become SIZE_MAX. */
bool editor_parse_place(const char *s, size_t n, size_t *line, size_t *column);

/* Lines of the help, made from the table of the keys. False if there is no line `i`. */
bool editor_help(size_t i, char keys[64], const char **text);
int editor_help_columns(const struct editor *e);
/* The largest useful value for `help_top`: 0 if the window has room for everything. */
size_t editor_help_last(const struct editor *e);

#endif
