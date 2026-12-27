/*
 * The terminal: its modes, its size, and waiting for keys and signals.
 *
 * Between terminal_enter() and terminal_leave() keys arrive one by one and
 * unseen, output never blocks, and signals are only noted. terminal_leave() puts
 * back everything as it was found.
 */
#ifndef TERMINAL_H
#define TERMINAL_H

#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <termios.h>

/* Larger windows are used up to this size, in both directions. */
#define TERMINAL_LARGEST 2000

/* Prepares the screen; sent by the user of this module before the first picture:
 * other screen, no cursor, no new line after the last column, marks around
 * pasted text. */
#define TERMINAL_BEGIN "\033[?1049h\033[?25l\033[?7l\033[?2004h"

/* One end of the terminal with what has to be put back. */
struct channel {
    int file;
    bool changed;
    int flags;
    struct termios found; /* as it was */
    struct termios ours;  /* as this program needs it */
};

#define TERMINAL_SIGNALS 7

struct terminal {
    bool has_keys;     /* standard input is a terminal that still answers */
    bool active;       /* between enter and leave */
    bool written;      /* something was sent, so the screen has to be put back */
    int channels;
    struct channel channel[2];
    sigset_t mask_before, mask_waiting;
    struct sigaction action_before[TERMINAL_SIGNALS];
};

/* What signals have told since the last question. */
struct terminal_news {
    int deadly;     /* the signal that asks the program to end, or 0 */
    bool stop;      /* SIGTSTP from outside */
    bool continued; /* the program was stopped, the terminal may have changed */
    bool resized;
};

/* Standard output has to be a terminal. False with errno if it does not obey.
 * In the background the program is stopped here until the user fetches it. */
bool terminal_enter(struct terminal *terminal);

/* After having been stopped by surprise: takes the terminal once more. */
bool terminal_take_again(struct terminal *terminal);

/* Safe to call at any time. */
void terminal_leave(struct terminal *terminal);

struct terminal_news terminal_news(void);

/* Stops the program like Ctrl-Z does, returns when it goes on. `everybody`: with
 * all processes that were started together, as if the terminal had done it. */
void terminal_stop(bool everybody);

/* Ends the program by a signal, so that the caller sees why. */
void terminal_die(int signal_number);

/* From the terminal, otherwise from LINES and COLUMNS, otherwise 80 x 24. */
void terminal_size(int *columns, int *rows);

/* Waits for input, a signal or the end of the time in nanoseconds; if asked
 * for, also until output is possible. True if there is input. */
bool terminal_wait(const struct terminal *terminal, bool output, int64_t time);

/* Both return the number of bytes, 0 if nothing is possible now.
 * terminal_write() returns -1 with errno if the terminal is out of order. */
ptrdiff_t terminal_read(struct terminal *terminal, unsigned char *bytes, size_t size);
ptrdiff_t terminal_write(struct terminal *terminal, const char *bytes, size_t size);

#endif
