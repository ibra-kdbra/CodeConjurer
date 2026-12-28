/* The editor on a real terminal. */
#ifndef MOJAN_SESSION_H
#define MOJAN_SESSION_H

#include "editor.h"
#include "screen.h"

/* Runs until the user quits and returns the exit status. If a signal ends the program, a changed
 * text is written to a file first, and the function does not return. */
int session_run(struct editor *e, enum colour_mode mode);

#endif
