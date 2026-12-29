{{#c}}
{{#library}}
{{#tests}}
{{#has_license}}
/* SPDX-License-Identifier: {{license_id}} */
{{/has_license}}
#include <{{identifier}}/{{identifier}}.h>

#include <stdio.h>

static int failures;

static void check(int passed, const char *condition, int line)
{
    if (!passed) {
        fprintf(stderr, "test_{{identifier}}.c:%d: %s is false\n", line, condition);
        failures++;
    }
}

#define CHECK(condition) check((condition) ? 1 : 0, #condition, __LINE__)

int main(void)
{
    const double values[] = {1.0, 2.0, 6.0};
    const double large[] = {1e308, 1e308, 1e308};
    double mean = -1.0;

    CHECK({{function_prefix}}mean(values, 3, &mean) == 0);
    CHECK(mean == 3.0);
    CHECK({{function_prefix}}mean(values, 1, &mean) == 0);
    CHECK(mean == 1.0);
    CHECK({{function_prefix}}mean(large, 3, &mean) == 0);
    CHECK(mean == 1e308);

    /* Wrong arguments are reported and leave the result alone. */
    CHECK({{function_prefix}}mean(values, 0, &mean) == -1);
    CHECK({{function_prefix}}mean(NULL, 3, &mean) == -1);
    CHECK({{function_prefix}}mean(values, 3, NULL) == -1);
    CHECK(mean == 1e308);

    return failures == 0 ? 0 : 1;
}
{{/tests}}
{{/library}}
{{/c}}
