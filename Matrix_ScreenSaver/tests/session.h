/*
 * Runs the program under test: either with its output in a pipe, or in a pseudo
 * terminal whose screen is followed by the model of screen.h.
 *
 * In a pseudo terminal, a small process takes the part of a shell with job
 * control. It starts the program in a process group of its own, notices when it
 * is stopped, and continues it on request.
 */
#ifndef SESSION_H
#define SESSION_H

#include "screen.h"

#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
#include <termios.h>

/* The file of the program; set by main(). */
extern const char *program_file;

/* What a run in a pipe gives back. */
struct run {
    int status;      /* exit status, or 128 and the number of the signal */
    char *output;    /* ends with a zero byte that does not count */
    size_t size;
    char errors[2000];
};

/* `arguments` is one string, separated by spaces; `extra` is one more argument
 * that may contain anything, or NULL. `environment` replaces the usual one of
 * "LC_ALL=C.UTF-8"; it is separated by spaces as well. */
struct run run_program(const char *arguments, const char *extra, const char *environment);
void run_free(struct run *run);

enum input { INPUT_TERMINAL, INPUT_NOTHING /* /dev/null */, INPUT_CLOSED };

struct launch {
    const char *arguments;
    const char *environment;
    int columns, rows;               /* that the terminal reports; can be 0 */
    int screen_columns, screen_rows; /* that the program should use, if different */
    enum input input;
    bool background;       /* start without the right to use the terminal */
    size_t memory;         /* limit in bytes; 0: none */
    void (*on_picture)(struct screen *screen, void *data);
    void *data;
};

struct session {
    struct screen screen;
    int terminal;          /* our end */
    int other_end;         /* the end of the program, to look at its modes */
    int events, commands, error_output;
    pid_t shell, program;
    struct termios modes;  /* before the start */

    bool stopped;
    int stops;             /* how often the program was stopped */
    bool ended;
    int status;            /* as in struct run */
    int processor_time;    /* that the program has used, in milliseconds */
    bool deaf;             /* what the program sends is not read */
    bool flags_changed;    /* the terminal was left in non-blocking mode */

    char errors[2000];
    size_t error_size;
    char last[64];         /* the last bytes of the output */
    size_t last_size;
};

/* Time that nothing should ever need, in milliseconds. */
#define PLENTY 20000

void session_start(struct session *session, const struct launch *launch);

/* Reads what the program sends for so many milliseconds. */
void session_listen(struct session *session, int milliseconds);

/* Listens until a condition holds; false if it does not within the time. */
bool session_until(struct session *session, bool (*condition)(const struct session *, long),
                   long number, int milliseconds);

bool session_pictures(struct session *session, long number); /* this many more */
bool session_between(struct session *session);               /* no picture is half finished */
bool session_clearing(struct session *session, long number); /* this many in all */
bool session_stopped(struct session *session, int stops);    /* this many in all */
bool session_ended(struct session *session);

void session_type(struct session *session, const char *bytes, size_t size);
void session_keys(struct session *session, const char *keys);
void session_window(struct session *session, int columns, int rows);
void session_signal(struct session *session, int signal_number);
/* Lets a stopped program go on, in the foreground or in the background. */
void session_continue(struct session *session, bool foreground);

/* The connection to the terminal breaks. */
void session_hang_up(struct session *session);

/* Checks that the terminal is as it was before the start: its modes, and with the
 * second one also its screen. */
void session_check_modes(struct session *session);
void session_check_restored(struct session *session);

/* Kills what is left and frees everything. */
void session_finish(struct session *session);

#endif
