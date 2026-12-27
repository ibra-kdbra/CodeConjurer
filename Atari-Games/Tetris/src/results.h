/* The list of the best results and the file that keeps it. */
#ifndef TETRIS_RESULTS_H
#define TETRIS_RESULTS_H

#include <stdbool.h>
#include <stdio.h>

enum {
    LIST_LENGTH = 10,
    NAME_LENGTH = 32,                /* characters */
    NAME_BYTES = 4 * NAME_LENGTH + 1, /* the same in UTF-8, with the end */
    DATE_BYTES = 21,                 /* 2026-12-27T18:30:00Z */
    MESSAGE_BYTES = 512
};

/* There are two kinds. The own one is counted by the rules of this program. A list with four columns (result,
 * points, level, name) comes from another way of counting, so its results are never mixed with the own ones. */
typedef struct {
    long long points;  /* own: the points; four columns: the first column, points times level */
    long long second;  /* own: completed rows; four columns: the second column */
    long level;
    char date[DATE_BYTES]; /* empty for four columns */
    char name[NAME_BYTES];
} Result;

typedef struct {
    Result entries[LIST_LENGTH];
    int count;
} Section;

typedef struct {
    Section own;
    Section four_columns;
} Results;

/* What was said about single lines while reading. */
typedef struct {
    int damaged_lines;
    int first_damaged; /* number of the line */
} Damage;

/* Removes control characters and broken UTF-8, cuts at 32 characters; "anonymous" if nothing is left. */
void clean_name(const char *raw, char name[NAME_BYTES]);
void date_now(char date[DATE_BYTES]);

/* Returns the place from 0, or -1 if the result is not among the best. An equal result that is there stays in
 * front. The same result with a date is taken only once. */
int section_insert(Section *section, const Result *result);

/* A file that does not exist is an empty list. Returns false with a message if there is no valid list;
 * `message` has MESSAGE_BYTES. */
bool results_read(const char *path, Results *results, Damage *damage, char *message);

/* Adds everything in `more` to the file, under a lock and with a new file that replaces the old one at the end.
 * On success `results` is what the file contains now and `place` the place of the first own entry of `more`.
 * On failure the file is unchanged and `results` is what would have been stored. */
bool results_add(const char *path, const Results *more, Results *results, int *place, Damage *damage,
                 char *message);

/* The usual place of the list. Returns false if there is none, for example without a home directory. */
bool results_usual_path(char *path, size_t size);

/* Prints both sections; the own entry number `marked` gets a mark, -1 for none. */
void results_print(FILE *output, const Results *results, int marked);

#endif
