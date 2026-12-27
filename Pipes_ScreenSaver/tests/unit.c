#include "unit.h"

#include "check.h"

#include <locale.h>
#include <stdio.h>

int main(int count, char **names)
{
    static const struct test tests[] = {
        { "random", test_random },
        { "number", test_number },
        { "arguments", test_arguments },
        { "colour", test_colour },
        { "strong_colours", test_strong_colours },
        { "keys", test_keys },
        { "speed", test_speed },
        { "text", test_text },
        { "painter", test_painter },
        { "picture_text", test_picture_text },
        { "styles", test_styles },
        { "examples", test_examples },
        { "edges", test_edges },
        { "rules", test_rules },
        { "bends", test_bends },
        { "begin", test_begin },
        { "join", test_join },
        { "fill", test_fill },
        { "colours", test_colours },
        { "rounds", test_rounds },
        { "options", test_options },
        { "help", test_help },
        { "output_rate", test_output_rate },
    };

    if (setlocale(LC_CTYPE, "C.UTF-8") == NULL && setlocale(LC_CTYPE, "en_US.UTF-8") == NULL) {
        printf("these tests need the locale C.UTF-8 or en_US.UTF-8\n");
        return 1;
    }
    return run_tests(tests, TEST_COUNT(tests), names + 1, count - 1);
}
