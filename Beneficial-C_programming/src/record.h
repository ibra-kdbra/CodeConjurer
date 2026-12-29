/*
 * The record of a stored program: everything that a new compilation would look at. The program may be used as long
 * as every fact in its record is still true.
 */
#ifndef RECORD_H
#define RECORD_H

#include "base.h"

enum fact_kind {
    FACT_CONTENT = 'C', /* a file has this digest */
    FACT_STATUS = 'S',  /* a file has the same inode, size and times: for shared libraries and program files */
    FACT_PROGRAM = 'P', /* a command name leads to this program file with this status */
    FACT_PRESENT = 'E', /* there is a file */
    FACT_ABSENT = 'A',  /* nothing exists there; a header that appears there would be found first */
    FACT_NO_FILE = 'N'  /* there is a directory, which compilers skip when they look for a header */
};

struct fact {
    enum fact_kind kind;
    const char *path;
    const char *state;
};

struct record {
    struct fact *fact;
    size_t count;
    size_t room;
    struct set known;

    /* Why the program must not be stored, or null. */
    const char *obstacle;
    /* Files that were changed after this moment may differ from what the compiler has read. */
    struct timespec start;

    struct buffer messages; /* what the compiler wrote */
    char *directory;        /* where the program is stored, relative to the store */
    char *program;          /* its name in there */
    char digest[65];
    size_t size;
};

void record_obstacle(struct record *record, const char *format, ...) PRINTF_LIKE(2, 3);

/* Call it before the compiler runs, for the paths that are already known: it makes the check for changes exact. */
void remember_way(struct record *record, const char *path);

/*
 * Each of these looks at the present state and adds a fact. If the state may have been another one when the compiler
 * looked, this is an obstacle.
 */
void record_file(struct record *record, const char *path);      /* content, or status for shared libraries */
void record_status(struct record *record, const char *path);
void record_program(struct record *record, const char *command);
void record_absence(struct record *record, const char *path);   /* adds nothing if there is a file */
void record_existence(struct record *record, const char *path); /* present or absent */

/* Null if all facts are true, otherwise the path of the first one that is not. */
const char *broken_fact(const struct record *record);

void write_record(const struct record *record, struct buffer *into);
bool parse_record(struct record *record, const struct buffer *from);

/* The first lines are enough to know the directory, the name and the size of the program. */
bool parse_record_head(struct record *record, const struct buffer *from);

#endif
