/* Reads the sample files in tests/data. */
#ifndef SAMPLES_H
#define SAMPLES_H

#include "check.h"

static const struct {
    const char *language, *file;
} samples[] = { { "c", "sample.c" },
                { "cpp", "sample.cpp" },
                { "python", "sample.py" },
                { "javascript", "sample.js" } };

static inline char *read_sample(const char *folder, const char *name, const char *suffix,
                                size_t *length)
{
    size_t capacity = 100000;
    char *text = check_memory(malloc(capacity)), path[1000];
    FILE *file;

    snprintf(path, sizeof path, "%s/%s%s", folder, name, suffix);
    file = fopen(path, "rb");
    if (file == NULL) {
        perror(path);
        exit(1);
    }
    *length = fread(text, 1, capacity - 1, file);
    fclose(file);
    text[*length] = '\0';
    return text;
}

#endif
