/* Reads numbers from the command line. The whole text has to be a number. */
#ifndef NUMBER_H
#define NUMBER_H

#include <stdint.h>

enum number_result { NUMBER_GOOD, NUMBER_WRONG, NUMBER_TOO_SMALL, NUMBER_TOO_LARGE };

/* Digits only: no sign, no spaces, no exponent. */
enum number_result number_whole(const char *text, uint64_t least, uint64_t most, uint64_t *number);

/* Decimal numbers are kept as whole numbers of billionths, because floating
 * point results could differ between machines. */
#define NUMBER_ONE UINT64_C(1000000000)

/* Digits with an optional decimal point. What is finer than a billionth is
 * rounded up. `least` and `most` count billionths; `most` is at most 10^18. */
enum number_result number_decimal(const char *text, uint64_t least, uint64_t most, uint64_t *number);

#endif
