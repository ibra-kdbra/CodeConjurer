/* A small set of checks for tests in C. Every check is counted; check_finish() is the exit status. */
#ifndef TETRIS_CHECK_H
#define TETRIS_CHECK_H

#include <stdbool.h>

#define CHECK(condition) check_true((condition), #condition, __FILE__, __LINE__)
#define CHECK_NUMBER(actual, expected) \
    check_number((long long)(actual), (long long)(expected), #actual, __FILE__, __LINE__)
#define CHECK_TEXT(actual, expected) check_text((actual), (expected), #actual, __FILE__, __LINE__)
#define CHECK_CONTAINS(actual, part) check_contains((actual), (part), #actual, __FILE__, __LINE__)

bool check_true(bool good, const char *what, const char *file, int line);
bool check_number(long long actual, long long expected, const char *what, const char *file, int line);
bool check_text(const char *actual, const char *expected, const char *what, const char *file, int line);
bool check_contains(const char *actual, const char *part, const char *what, const char *file, int line);

/* Names the case that the next failures belong to. */
void check_case(const char *name);
int check_finish(void);

#endif
