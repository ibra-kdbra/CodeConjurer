/* Runs the compiler. */
#ifndef PROCESS_H
#define PROCESS_H

#include "base.h"

/*
 * Remembers what has to be the same again when the program starts: signals, file mode mask, closed standard
 * descriptors. Call it before anything else is opened.
 */
void remember_state(void);
void restore_state(void);

/*
 * From now on a signal that ends this program is noted, passed on to a running command, and takes effect after the
 * temporary files are removed: in run_command(), restore_state() or stop_if_ended().
 */
void watch_signals(void);
void stop_if_ended(void);

struct run {
    const struct list *command;   /* command->item[0] is what the command calls itself */
    const char *executable;
    const char *input;            /* a file for standard input, null for none */
    const char *temporary;        /* the directory for the command's own temporary files */
    struct buffer *messages;      /* gets everything that was written, may be null */
    struct buffer *output;        /* gets standard output, which otherwise goes to standard error; may be null */
    bool silent;                  /* messages are not shown */
};

/*
 * Returns true if the command ended with status 0. Whoever stops this program meanwhile with a signal stops the
 * command and all its helpers; then this function does not return.
 */
bool run_command(const struct run *run);

/* Repeats stored messages. The colours for a terminal are left out if they do not go to one now. */
void show_messages(const struct buffer *messages);

void show_command(const char *title, const struct list *command);

#endif
