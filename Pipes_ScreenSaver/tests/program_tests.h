/* All tests that start the program. */
#ifndef PROGRAM_TESTS_H
#define PROGRAM_TESTS_H

#include "program.h"

#include <stdint.h>

/* Command lines with --print and the check sums of their output. All of them name
 * a style, because without one it depends on the locale. */
#define STORED_SUMS \
    { "--print 80x24 --seed 0 --style heavy", UINT64_C(0xFD9B03F37BF22327) }, \
    { "--print 80x24 --seed 1 --style heavy", UINT64_C(0x27A318F550C9E1BA) }, \
    { "--print 80x24 --seed 18446744073709551615 --style heavy", UINT64_C(0x462F6403A6E8B610) }, \
    { "--print 40x10 --frames 200 --seed 7 --style ascii", UINT64_C(0x16FAD694B16DF1CE) }, \
    { "--print 1000x1000 --frames 2000 --seed 7 --pipes 1000 --turn 2.5 --style double --cross join", UINT64_C(0x5013EE3520554F0E) }, \
    { "--print 33x44 --frames 9000 --seed 5 --pipes 7 --fill 60 --style round --cross join --colors 24bit", UINT64_C(0x38F0404C0E407B52) }, \
    { "--print 33x44 --seed 5 --pipes 20 --fill 100 --style light --colors 24bit --color random", UINT64_C(0xCE0FC59E0045CCD0) }, \
    { "--print 33x44 --seed 5 --pipes 20 --style heavy --colors 256 --color ff8000 --variance 255", UINT64_C(0x360F853D9CFF88A6) }, \
    { "--print 33x44 --seed 5 --pipes 20 --style ascii --colors 16 --color white --variance 120", UINT64_C(0x3424CC7D9810FD09) },

/* program_print.c */
void test_print_sizes(void);
void test_print_seeds(void);
void test_print_styles(void);
void test_print_colours(void);
void test_print_warmup(void);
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
void test_new_beginning(void);
void test_full_window(void);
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
