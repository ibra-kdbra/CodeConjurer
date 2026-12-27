/* The terminal: single keys without echo, the alternate screen, signals, and the way back. */
#ifndef TETRIS_TERMINAL_H
#define TETRIS_TERMINAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What has happened since the last call of terminal_wait(). */
typedef struct {
    bool input;     /* bytes can be read */
    bool end;       /* a signal asks the program to end */
    bool stop;      /* Ctrl-Z */
    bool resumed;   /* the program continues after a stop */
    bool resized;
} TerminalEvents;

/* True if input and output are terminals. */
bool terminal_available(void);

/* Remembers the settings and prepares the signals. After a crash the terminal is put back by itself.
 * Signals that ask for the end only arrive in terminal_wait(): what follows the game, storing the result and
 * printing it, is not cut short by a second Ctrl-C. Returns false and sets errno if the terminal refuses. */
bool terminal_open(void);
/* Single keys, alternate screen, no cursor. */
bool terminal_enter(void);
/* Back to the settings and the screen from before. Can be called twice. */
void terminal_leave(void);
/* Stops the program like Ctrl-Z does without a handler; returns when it continues. */
void terminal_stop(void);

/* Waits at most so many microseconds, or for ever if the number is negative. */
TerminalEvents terminal_wait(int64_t microseconds);

/* Reads what is there. Returns false if the terminal has gone. */
bool terminal_read(unsigned char *bytes, size_t size, size_t *count);
void terminal_write(const char *text, size_t length);
void terminal_size(int *columns, int *rows);

/* Microseconds of a clock that never goes back. */
int64_t clock_now(void);

#endif
