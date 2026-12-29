{{#c}}
{{#executable}}
{{#tests}}
{{#has_license}}
/* SPDX-License-Identifier: {{license_id}} */
{{/has_license}}
#include "greeting.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void check(int passed, const char *condition, int line)
{
    if (!passed) {
        fprintf(stderr, "test_greeting.c:%d: %s is false\n", line, condition);
        failures++;
    }
}

#define CHECK(condition) check((condition) ? 1 : 0, #condition, __LINE__)

int main(void)
{
    char text[14];

    CHECK({{function_prefix}}greeting(text, sizeof text, "world") == 0);
    CHECK(strcmp(text, "Hello, world!") == 0);

    /* One byte less is not enough for the end of the string. */
    CHECK({{function_prefix}}greeting(text, sizeof text - 1, "world") == -1);
    CHECK(text[0] == '\0');

    CHECK({{function_prefix}}greeting(text, sizeof text, "") == -1);
    CHECK({{function_prefix}}greeting(text, sizeof text, NULL) == -1);
    CHECK({{function_prefix}}greeting(NULL, 0, "world") == -1);

    return failures == 0 ? 0 : 1;
}
{{/tests}}
{{/executable}}
{{/c}}
