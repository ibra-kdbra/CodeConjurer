#include "check.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define SHOWN_FAILURES 20

static int failures;
static char current_case[300];

static void failed(const char *file, int line)
{
    if (++failures == SHOWN_FAILURES + 1)
        printf("    further failures are not shown\n");
    if (failures <= SHOWN_FAILURES)
        printf("    %s:%d: %s%s", file, line, current_case, current_case[0] != '\0' ? ": " : "");
}

bool check_true(bool good, const char *file, int line, const char *text)
{
    if (!good) {
        failed(file, line);
        if (failures <= SHOWN_FAILURES)
            printf("not true: %s\n", text);
    }
    return good;
}

bool check_number(long long actual, long long expected, const char *file, int line, const char *text)
{
    if (actual != expected) {
        failed(file, line);
        if (failures <= SHOWN_FAILURES)
            printf("%s is %lld, expected %lld\n", text, actual, expected);
    }
    return actual == expected;
}

bool check_text(const char *actual, const char *expected, const char *file, int line, const char *text)
{
    bool good = strcmp(actual, expected) == 0;
    if (!good) {
        failed(file, line);
        if (failures <= SHOWN_FAILURES)
            printf("%s is \"%s\", expected \"%s\"\n", text, actual, expected);
    }
    return good;
}

void check_case(const char *format, ...)
{
    va_list values;

    va_start(values, format);
    (void)vsnprintf(current_case, sizeof current_case, format, values);
    va_end(values);
}

int run_tests(const struct test *tests, int count, char **names, int name_count)
{
    int failed_tests = 0, done = 0;

    for (int i = 0; i < count; ++i) {
        bool wanted = name_count == 0;
        for (int k = 0; k < name_count; ++k)
            wanted = wanted || strcmp(names[k], tests[i].name) == 0;
        if (!wanted)
            continue;

        failures = 0;
        current_case[0] = '\0';
        tests[i].run();
        printf("%-6s %s\n", failures == 0 ? "ok" : "FAILED", tests[i].name);
        (void)fflush(stdout);
        failed_tests += failures != 0;
        ++done;
    }
    printf("%d of %d tests failed\n", failed_tests, done);
    return failed_tests != 0 || done == 0;
}
