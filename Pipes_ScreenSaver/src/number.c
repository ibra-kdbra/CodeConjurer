#include "number.h"

#include <stdbool.h>
#include <stddef.h>

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

/* Reads digits up to the first other character. Stops counting at the largest
 * number, which is far above every limit but one, and reports that. */
static const char *read_digits(const char *text, uint64_t *number, bool *overflow)
{
    *number = 0;
    *overflow = false;
    for (; is_digit(*text); ++text) {
        unsigned digit = (unsigned)(*text - '0');
        if (*number > (UINT64_MAX - digit) / 10) {
            *overflow = true;
            *number = UINT64_MAX;
        } else if (!*overflow) {
            *number = 10 * *number + digit;
        }
    }
    return text;
}

enum number_result number_whole(const char *text, uint64_t least, uint64_t most, uint64_t *number)
{
    uint64_t value;
    bool overflow;
    const char *end = read_digits(text, &value, &overflow);

    if (end == text || *end != '\0')
        return NUMBER_WRONG;
    if (overflow || value > most)
        return NUMBER_TOO_LARGE;
    if (value < least)
        return NUMBER_TOO_SMALL;
    *number = value;
    return NUMBER_GOOD;
}

enum number_result number_decimal(const char *text, uint64_t least, uint64_t most, uint64_t *number)
{
    uint64_t whole, fraction = 0;
    bool overflow, rest = false;
    const char *end = read_digits(text, &whole, &overflow);
    bool digits = end != text;

    if (*end == '.') {
        const char *first = ++end;
        for (uint64_t unit = NUMBER_ONE / 10; is_digit(*end); ++end, unit /= 10) {
            fraction += unit * (uint64_t)(*end - '0');
            rest = rest || (unit == 0 && *end != '0');
        }
        digits = end != first; /* "5." is a sentence, not a number */
    }
    if (!digits || *end != '\0')
        return NUMBER_WRONG;
    if (overflow || whole > most / NUMBER_ONE)
        return NUMBER_TOO_LARGE;

    uint64_t value = whole * NUMBER_ONE + fraction;
    if (value + rest > most)
        return NUMBER_TOO_LARGE;
    if (value < least)
        return NUMBER_TOO_SMALL;
    *number = value + rest;
    return NUMBER_GOOD;
}
