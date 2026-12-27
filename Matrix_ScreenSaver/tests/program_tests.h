/* All tests that start the program. */
#ifndef PROGRAM_TESTS_H
#define PROGRAM_TESTS_H

#include "program.h"

#include <stdint.h>

/* Command lines with --print and the check sums of their output. */
#define STORED_SUMS \
    { "--print 80x24 --seed 0", UINT64_C(0x2FD7326AA8C35067) }, \
    { "--print 80x24 --seed 1", UINT64_C(0x61FE01BCC20EA0F6) }, \
    { "--print 80x24 --seed 18446744073709551615", UINT64_C(0xBBB4F7BF8036F8A8) }, \
    { "--print 40x10 --frames 60 --seed 7", UINT64_C(0xFE9302B99A9B3BD0) }, \
    { "--print 1000x1000 --frames 700 --seed 7 --rate 100 --gap 0 --length 1-1000", UINT64_C(0xDE06D2E9D28C536F) }, \
    { "--print 33x44 --frames 200 --seed 5 --rate 12.5 --gap 3 --length 2-9 --colors 24bit", UINT64_C(0x35330A2D672FF10A) }, \
    { "--print 33x44 --seed 5 --chars binary --colors 256 --color ff8000 --variance 255", UINT64_C(0xC1AC4D7B1C36E01B) }, \
    { "--print 33x44 --seed 5 --chars digits --colors 16 --color white", UINT64_C(0x56DCD372E3001885) },

/* program_print.c */
void test_print_sizes(void);
void test_print_seeds(void);
void test_print_colours(void);
void test_messages(void);
void test_help_and_version(void);
void test_lost_output(void);

/* program_terminal.c */
void test_pictures(void);
void test_colour_modes(void);
void test_ways_out(void);
void test_limits(void);
void test_quit_keys(void);
void test_harmless_keys(void);
void test_any_key(void);
void test_pause(void);
void test_speed_keys(void);
void test_many_keys(void);
void test_flow_control(void);
void test_window(void);
void test_window_storm(void);
void test_window_unknown(void);
void test_suspend(void);
void test_background(void);
void test_surprising_stop(void);
void test_no_input(void);
void test_no_terminal(void);
void test_hang_up(void);
void test_slow_reader(void);
void test_dead_reader(void);
void test_locale(void);
void test_no_memory(void);
void test_memory_growth(void);

#endif
