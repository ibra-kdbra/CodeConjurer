#include "check.h"

#include <stdio.h>
#include <string.h>

static int checks, failures;
static const char *current = "";

void check_case(const char *name)
{
    current = name;
}

static bool count(bool good, const char *what, const char *file, int line)
{
    checks++;
    if (!good) {
        failures++;
        printf("%s:%d: [%s] %s\n", file, line, current, what);
    }
    return good;
}

bool check_true(bool good, const char *what, const char *file, int line)
{
    return count(good, what, file, line);
}

bool check_number(long long actual, long long expected, const char *what, const char *file, int line)
{
    if (!count(actual == expected, what, file, line))
        printf("    is %lld, should be %lld\n", actual, expected);
    return actual == expected;
}

bool check_text(const char *actual, const char *expected, const char *what, const char *file, int line)
{
    const bool good = strcmp(actual, expected) == 0;
    if (!count(good, what, file, line))
        printf("--- is\n%s\n--- should be\n%s\n---\n", actual, expected);
    return good;
}

bool check_contains(const char *actual, const char *part, const char *what, const char *file, int line)
{
    const bool good = strstr(actual, part) != NULL;
    if (!count(good, what, file, line))
        printf("--- does not contain \"%s\"\n%s\n---\n", part, actual);
    return good;
}

int check_finish(void)
{
    printf("%d checks, %d failures\n", checks, failures);
    return failures > 0 || checks == 0;
}
