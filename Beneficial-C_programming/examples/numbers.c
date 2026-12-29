#!/bin/sh
#if 0
exec "$(dirname -- "$0")/../c" "$0" "$@"
#endif
/* Prints random numbers from the generator of the system, one per line. Needs only the C library. */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int usage(FILE *stream, const char *name)
{
    fprintf(stream,
            "usage: %s [COUNT [LOWEST HIGHEST]]\n"
            "Prints COUNT random whole numbers from LOWEST to HIGHEST, without the arguments ten from 1 to 100.\n",
            name);
    return stream == stdout ? EXIT_SUCCESS : EXIT_FAILURE;
}

static int read_number(const char *text, long long *number)
{
    char *end;
    errno = 0;
    *number = strtoll(text, &end, 10);
    return *text && !*end && !errno;
}

/* Every value from 0 to `last` is equally likely: values from the incomplete last part of the range are thrown away. */
static int pick(FILE *source, uint64_t last, uint64_t *value)
{
    uint64_t count = last + 1; /* 0 stands for all 2^64 values */
    uint64_t reject = count ? (UINT64_MAX - count + 1) % count : 0;
    do
        if (fread(value, sizeof *value, 1, source) != 1)
            return 0;
    while (*value < reject);
    if (count)
        *value %= count;
    return 1;
}

int main(int count, char **word)
{
    long long amount = 10, lowest = 1, highest = 100;
    if (count == 2 && (strcmp(word[1], "-h") == 0 || strcmp(word[1], "--help") == 0))
        return usage(stdout, word[0]);
    if ((count != 1 && count != 2 && count != 4) || (count >= 2 && !read_number(word[1], &amount)) ||
        (count == 4 && (!read_number(word[2], &lowest) || !read_number(word[3], &highest))) || amount < 0 || lowest > highest)
        return usage(stderr, word[0]);

    FILE *source = fopen("/dev/urandom", "rb");
    if (!source) {
        fprintf(stderr, "%s: cannot open /dev/urandom: %s\n", word[0], strerror(errno));
        return EXIT_FAILURE;
    }
    uint64_t value;
    for (long long i = 0; i < amount && !ferror(stdout); i++) {
        if (!pick(source, (uint64_t)highest - (uint64_t)lowest, &value)) {
            fprintf(stderr, "%s: cannot read random bytes\n", word[0]);
            return EXIT_FAILURE;
        }
        uint64_t result = (uint64_t)lowest + value;
        if (result > INT64_MAX)
            printf("-%llu\n", (unsigned long long)(0 - result));
        else
            printf("%llu\n", (unsigned long long)result);
    }
    fclose(source);
    if (fflush(stdout) != 0) {
        fprintf(stderr, "%s: cannot write: %s\n", word[0], strerror(errno));
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
