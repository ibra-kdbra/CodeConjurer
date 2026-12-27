/* A small set of tools for tests: checks that report where they failed, and a
 * main program that runs all tests or those named on its command line. */
#ifndef CHECK_H
#define CHECK_H

#include <stdbool.h>

struct test {
    const char *name;
    void (*run)(void);
};

#define TEST_COUNT(tests) ((int)(sizeof(tests) / sizeof((tests)[0])))

/* Returns the status for main(): 0 if nothing failed. `names` are the tests to
 * run; without names, all of them. */
int run_tests(const struct test *tests, int count, char **names, int name_count);

/* Both checks return whether they were successful. */
bool check_true(bool good, const char *file, int line, const char *text);
bool check_number(long long actual, long long expected, const char *file, int line, const char *text);
bool check_text(const char *actual, const char *expected, const char *file, int line, const char *text);

#define CHECK(condition) check_true((condition), __FILE__, __LINE__, #condition)
#define CHECK_NUMBER(actual, expected) \
    check_number((long long)(actual), (long long)(expected), __FILE__, __LINE__, #actual)
#define CHECK_TEXT(actual, expected) check_text((actual), (expected), __FILE__, __LINE__, #actual)

/* A remark about the current case, shown if a check fails after it. */
#if defined(__GNUC__)
__attribute__((format(printf, 1, 2)))
#endif
void check_case(const char *format, ...);

#endif
