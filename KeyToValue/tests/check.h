/* A very small test framework, and helpers shared by the tests. */
#ifndef CHECK_H
#define CHECK_H

#include "k2v/k2v.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int check_failures;
static const char *check_context = "";

/* The context names the table row that is being tested. */
#define CONTEXT(text) (check_context = (text))

#define CHECK(condition)                                                                     \
    do {                                                                                     \
        if (!(condition))                                                                    \
            check_fail(__FILE__, __LINE__, #condition);                                      \
    } while (0)

#define CHECK_SIZE(actual, expected)                                                         \
    do {                                                                                     \
        size_t actual_ = (size_t)(actual), expected_ = (size_t)(expected);                   \
        if (actual_ != expected_) {                                                          \
            check_fail(__FILE__, __LINE__, #actual " == " #expected);                        \
            fprintf(stderr, "    actual %zu, expected %zu\n", actual_, expected_);           \
        }                                                                                    \
    } while (0)

#define CHECK_TEXT(actual, expected)                                                         \
    do {                                                                                     \
        const char *actual_ = (actual), *expected_ = (expected);                             \
        if (actual_ == NULL || strcmp(actual_, expected_) != 0) {                            \
            check_fail(__FILE__, __LINE__, #actual " == " #expected);                        \
            fprintf(stderr, "    actual   \"%s\"\n    expected \"%s\"\n",                    \
                    actual_ == NULL ? "(null)" : actual_, expected_);                        \
        }                                                                                    \
    } while (0)

#define CHECK_STATUS(actual, expected)                                                       \
    do {                                                                                     \
        k2v_status actual_ = (actual), expected_ = (expected);                               \
        if (actual_ != expected_) {                                                          \
            check_fail(__FILE__, __LINE__, #actual " == " #expected);                        \
            fprintf(stderr, "    actual \"%s\"\n", k2v_status_text(actual_));                \
        }                                                                                    \
    } while (0)

static inline void check_fail(const char *file, int line, const char *what)
{
    if (++check_failures > 50)
        exit(1);
    fprintf(stderr, "%s:%d: failed: %s\n", file, line, what);
    if (check_context[0] != '\0')
        fprintf(stderr, "    with %s\n", check_context);
}

static inline int check_result(void)
{
    if (check_failures != 0) {
        fprintf(stderr, "%d check(s) failed\n", check_failures);
        return 1;
    }
    return 0;
}

static inline void *check_memory(void *block)
{
    if (block == NULL) {
        fputs("the test itself is out of memory\n", stderr);
        exit(1);
    }
    return block;
}

/* Loads text from a buffer that ends exactly after its last byte, so that
 * reading too far is noticed by the address sanitizer. */
static inline k2v_doc *load_bytes(const char *text, size_t length)
{
    char *exact = check_memory(malloc(length == 0 ? 1 : length));
    k2v_doc *doc = NULL;

    memcpy(exact, text, length);
    CHECK_STATUS(k2v_load(length == 0 ? NULL : exact, length, NULL, &doc, NULL), K2V_OK);
    free(exact);
    if (doc == NULL)
        exit(1);
    return doc;
}

static inline k2v_doc *load_text(const char *text)
{
    return load_bytes(text, strlen(text));
}

static inline void check_written(const k2v_doc *doc, const char *expected, size_t length)
{
    char *text = NULL;
    size_t written = 0;

    CHECK_STATUS(k2v_write(doc, &text, &written), K2V_OK);
    CHECK_SIZE(written, length);
    if (written != length || memcmp(text, expected, length) != 0) {
        check_fail(__FILE__, __LINE__, "the document is written as expected");
        fprintf(stderr, "    written  \"%s\"\n    expected \"%.*s\"\n", text, (int)length, expected);
    }
    CHECK(text[written] == '\0');
    k2v_free(text);
}

#define CHECK_WRITTEN(doc, text) check_written((doc), (text), strlen(text))

/* A small generator with a fixed sequence for each seed (xorshift64). */
static inline unsigned random_below(uint64_t *state, unsigned limit)
{
    *state ^= *state << 13;
    *state ^= *state >> 7;
    *state ^= *state << 17;
    return (unsigned)((*state >> 32) % limit);
}

#endif
