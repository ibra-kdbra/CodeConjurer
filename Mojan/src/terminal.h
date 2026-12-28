/* The real terminal: its modes, its size, and the signals. */
#ifndef MOJAN_TERMINAL_H
#define MOJAN_TERMINAL_H

#include "platform.h"

/* False if standard input or output is no terminal; `reason` then says so. */
bool terminal_open(char reason[256]);
/* Keys one by one, the other screen, paste with marks. Also used after the program was stopped.
 * False if the terminal is gone or an ending signal has come. */
bool terminal_start(void);
/* Puts everything back. Safe in a signal handler, and does nothing the second time. It gives up
 * after a short time if the terminal does not accept anything. */
void terminal_stop(void);
/* False if the terminal does not know its size. */
bool terminal_size(int *rows, int *cols);

int terminal_input(void);
int terminal_output(void);
/* Writes what the terminal takes now, without waiting: the number of bytes, or -1 if it is gone. */
ptrdiff_t terminal_write(const char *s, size_t n);
/* A last message after terminal_stop(). */
void terminal_say(const char *text);

/* Catches the signals. `crashed` is called when the program has failed, in the signal handler. */
void signals_catch(void (*crashed)(void));
/* Readable when a signal has come. */
int signals_input(void);
void signals_drain(void);
/* Number of the first signal that asks the program to end, or 0. */
int signals_end(void);
bool signals_take_stop(void);
bool signals_take_continue(void);
bool signals_take_resize(void);
/* Stops the program as SIGTSTP does and returns when it goes on; `group` includes the programs
 * that were started together with this one. */
void signals_stop_here(bool group);
/* Ends the program by this signal. */
void signals_die(int sig);

/* Milliseconds of a clock that never jumps. */
int64_t clock_ms(void);

#endif
