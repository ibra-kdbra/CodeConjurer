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
        { "keys", test_keys },
        { "speed", test_speed },
        { "text", test_text },
        { "painter", test_painter },
        { "picture_text", test_picture_text },
        { "rain_example", test_rain_example },
        { "rain_rules", test_rain_rules },
        { "rain_lengths", test_rain_lengths },
        { "rain_rate", test_rain_rate },
        { "rain_begin", test_rain_begin },
        { "rain_window", test_rain_window },
        { "rain_wall", test_rain_wall },
        { "rain_store", test_rain_store },
        { "rain_colours", test_rain_colours },
        { "characters", test_characters },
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
