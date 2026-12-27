/* Name and version of the program, and its way to report a problem. */
#ifndef PROGRAM_H
#define PROGRAM_H

#define PROGRAM_NAME "matrix"
#define PROGRAM_VERSION "1.0"

enum exit_status { STATUS_DONE = 0, STATUS_FAILED = 1, STATUS_USAGE = 2 };

/* Writes one line to standard error, with the name of the program in front. */
#if defined(__GNUC__)
__attribute__((format(printf, 1, 2)))
#endif
void complain(const char *format, ...);

#endif
