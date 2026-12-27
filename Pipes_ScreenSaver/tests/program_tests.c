#include "program_tests.h"

#include "check.h"
#include "session.h"

#include <stdio.h>

int main(int count, char **arguments)
{
    static const struct test tests[] = {
        { "print_sizes", test_print_sizes },
        { "print_seeds", test_print_seeds },
        { "print_styles", test_print_styles },
        { "print_colours", test_print_colours },
        { "print_warmup", test_print_warmup },
        { "messages", test_messages },
        { "help_and_version", test_help_and_version },
        { "lost_output", test_lost_output },
        { "pictures", test_pictures },
        { "colour_modes", test_colour_modes },
        { "ways_out", test_ways_out },
        { "limits", test_limits },
        { "quit_keys", test_quit_keys },
        { "harmless_keys", test_harmless_keys },
        { "any_key", test_any_key },
        { "pause", test_pause },
        { "new_beginning", test_new_beginning },
        { "full_window", test_full_window },
        { "speed_keys", test_speed_keys },
        { "many_keys", test_many_keys },
        { "flow_control", test_flow_control },
        { "window", test_window },
        { "window_storm", test_window_storm },
        { "window_unknown", test_window_unknown },
        { "suspend", test_suspend },
        { "background", test_background },
        { "surprising_stop", test_surprising_stop },
        { "no_input", test_no_input },
        { "no_terminal", test_no_terminal },
        { "hang_up", test_hang_up },
        { "slow_reader", test_slow_reader },
        { "dead_reader", test_dead_reader },
        { "locale", test_locale },
        { "no_memory", test_no_memory },
        { "memory_growth", test_memory_growth },
    };

    if (count < 2) {
        printf("usage: %s PROGRAM [TEST...]\n", arguments[0]);
        return 2;
    }
    program_file = arguments[1];
    return run_tests(tests, TEST_COUNT(tests), arguments + 2, count - 2);
}
