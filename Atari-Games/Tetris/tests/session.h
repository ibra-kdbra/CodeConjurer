/* Runs a program inside a terminal that belongs to the test, below a small shell, and reads its screen. */
#ifndef TETRIS_SESSION_H
#define TETRIS_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
#include <termios.h>

enum { SCREEN_ROWS_MAX = 60, SCREEN_COLUMNS_MAX = 200 };

typedef struct {
    int columns, rows;
    int x, y;
    int saved_x, saved_y; /* where the cursor was on the normal screen */
    bool alternate; /* the second screen is shown */
    bool cursor;    /* the cursor is visible */
    bool coloured;  /* a style other than normal was used */
    int strange;    /* sequences that this terminal does not know */
    char normal[SCREEN_ROWS_MAX][SCREEN_COLUMNS_MAX + 1];
    char second[SCREEN_ROWS_MAX][SCREEN_COLUMNS_MAX + 1];
    char sequence[64]; /* of the sequence that is just arriving */
    size_t sequence_length;
} Emulator;

typedef struct {
    int terminal; /* the side of the test */
    int line;     /* the side of the program, held open to look at the settings */
    pid_t shell;
    int orders, reports; /* pipes to and from the shell */
    pid_t program;
    long written; /* bytes that the program has written */
    struct termios before;
    Emulator screen;
} Session;

/* Starts the program in its own process group in the foreground, like a shell does. `arguments` and `environment`
 * end with NULL; arguments[0] is the program. */
bool session_start(Session *session, const char *const *arguments, const char *const *environment, int columns,
                   int rows);
void session_send(Session *session, const char *keys);
void session_send_bytes(Session *session, const char *bytes, size_t count);
/* Reads until the text is on the screen that is visible now. Returns false after ten seconds. */
bool session_wait_for(Session *session, const char *text);
bool session_wait_without(Session *session, const char *text);
/* Reads whatever arrives in this time. */
void session_listen(Session *session, int milliseconds);
void session_resize(Session *session, int columns, int rows);
/* The lines of the visible screen, without blanks at their ends. */
const char *session_screen(const Session *session);

/* Waits until the program has stopped, for example after Ctrl-Z. */
bool session_wait_stopped(Session *session);
/* Continues it in the foreground, after the "shell" has written over the screen. */
void session_foreground(Session *session);
/* Waits for the end and returns the status as in a shell: 128 + number after a signal, -1 after ten seconds. */
int session_wait_end(Session *session);
/* True if the settings of the terminal are the ones from before. */
bool session_settings_restored(const Session *session);
/* Takes the terminal away. */
void session_hang_up(Session *session);
void session_close(Session *session);

#endif
