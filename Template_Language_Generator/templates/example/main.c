{{#c}}
{{#library}}
{{#has_license}}
/* SPDX-License-Identifier: {{license_id}} */
{{/has_license}}
/* Prints the mean of the numbers on the command line. */
#include <{{identifier}}/{{identifier}}.h>

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char *argv[])
{
    double *values;
    double mean;
    int count = argc - 1;
    int i;

    if (count < 1) {
        fputs("usage: example NUMBER...\n", stderr);
        return 2;
    }

    values = malloc((size_t)count * sizeof *values);
    if (values == NULL) {
        perror("example");
        return EXIT_FAILURE;
    }
    for (i = 0; i < count; i++) {
        char *end;

        values[i] = strtod(argv[i + 1], &end);
        if (end == argv[i + 1] || *end != '\0') {
            fprintf(stderr, "example: not a number: %s\n", argv[i + 1]);
            free(values);
            return 2;
        }
    }

    if ({{function_prefix}}mean(values, (size_t)count, &mean) != 0) {
        fputs("example: there is no mean of these values\n", stderr);
        free(values);
        return EXIT_FAILURE;
    }
    free(values);

    if (printf("%g\n", mean) < 0 || fflush(stdout) != 0) {
        perror("example");
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
{{/library}}
{{/c}}
