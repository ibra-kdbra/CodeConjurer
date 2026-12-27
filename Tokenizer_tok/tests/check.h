/* A very small test framework, and helpers shared by the tests. */
#ifndef CHECK_H
#define CHECK_H

#include "tok/tok.h"

#include <stdint.h>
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
        tok_status actual_ = (actual), expected_ = (expected);                               \
        if (actual_ != expected_) {                                                          \
            check_fail(__FILE__, __LINE__, #actual " == " #expected);                        \
            fprintf(stderr, "    actual \"%s\"\n", tok_status_text(actual_));                \
        }                                                                                    \
    } while (0)

static inline void check_fail(const char *file, int line, const char *what)
{
    if (++check_failures > 50)
        exit(1);
    fprintf(stderr, "%s:%d: failed: %s\n", file, line, what);
    if (check_context[0] != '\0')
        fprintf(stderr, "    with %.300s\n", check_context);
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

static inline tok_rules *rules_of(const tok_language *language)
{
    tok_rules *rules = NULL;
    tok_rule_error error = { TOK_RULES_NONE, 0, 0, false, TOK_RULE_FINE };

    if (tok_rules_new(language, NULL, &rules, &error) != TOK_OK) {
        char text[200];

        tok_rule_error_text(&error, text, sizeof text);
        fprintf(stderr, "cannot prepare rules: %s\n", text);
        exit(1);
    }
    return rules;
}

/* Tokenizes from a buffer that ends exactly after the last byte, so that the
 * address sanitizer notices reading too far. */
static inline tok_list *tokenize_bytes(const tok_rules *rules, const char *text, size_t length)
{
    char *exact = check_memory(malloc(length == 0 ? 1 : length));
    tok_list *list = NULL;

    memcpy(exact, text, length);
    CHECK_STATUS(tok_tokenize(rules, length == 0 ? NULL : exact, length, NULL, &list), TOK_OK);
    free(exact);
    if (list == NULL)
        exit(1);
    return list;
}

/*
 * Checks what must be true for every text: the tokens joined are the text, no
 * token is empty, the positions are those counted here from the raw text, and
 * each malformed token has its diagnostic.
 */
static inline void check_invariants(const tok_list *list, const char *text, size_t length)
{
    size_t at = 0, line = 1, column = 1, problems = 0, i, j;
    tok_diagnostic d;
    tok_token t;

    for (i = 0; tok_get(list, i, &t) == TOK_OK; i++) {
        CHECK(t.length > 0);
        CHECK(t.has_position);
        CHECK_SIZE(t.offset, at);
        CHECK_SIZE(t.line, line);
        CHECK_SIZE(t.column, column);
        CHECK(t.length <= length - at && memcmp(t.text, text + at, t.length) == 0);
        if (t.length > length - at)
            return;
        CHECK(t.text[t.length] == '\0');
        if (t.malformed) {
            CHECK_STATUS(tok_diagnostic_at(list, problems++, &d), TOK_OK);
            CHECK(d.problem != TOK_PROBLEM_NONE);
            CHECK_SIZE(d.offset, at);
            CHECK_SIZE(d.line, line);
            CHECK_SIZE(d.column, column);
        }
        for (j = at; j < at + t.length; j++) {
            bool ends = text[j] == '\n' ||
                        (text[j] == '\r' && (j + 1 == length || text[j + 1] != '\n'));

            line += ends;
            column = ends ? 1 : column + 1;
        }
        at += t.length;
    }
    CHECK_SIZE(at, length);
    CHECK_SIZE(problems, tok_diagnostic_count(list));
}

/*
 * Compares a list with a short description: tokens separated by blanks, each a
 * letter for the type, "!" if malformed, ":" and the text. White space tokens
 * are written "_". Texts contain no blanks; "~" stands for a blank and "|" for a
 * line feed.
 */
static inline char *describe(const tok_list *list)
{
    static const char letters[] = "CPONSXTKFV"; /* in the order of tok_type; X: separator */
    char *out = check_memory(malloc(16));
    size_t used = 0, i, j;
    tok_token t;

    for (i = 0; tok_get(list, i, &t) == TOK_OK; i++) {
        out = check_memory(realloc(out, used + t.length + 8));
        if (i > 0)
            out[used++] = ' ';
        if (t.is_space) {
            out[used++] = '_';
            continue;
        }
        out[used++] = letters[t.type];
        if (t.malformed)
            out[used++] = '!';
        out[used++] = ':';
        for (j = 0; j < t.length; j++)
            out[used++] = t.text[j] == ' ' ? '~' : t.text[j] == '\n' ? '|' : t.text[j];
    }
    out[used] = '\0';
    return out;
}

static inline void check_tokens(const tok_rules *rules, const char *source, const char *expected)
{
    tok_list *list = tokenize_bytes(rules, source, strlen(source));
    char *found = describe(list);

    CONTEXT(source);
    CHECK_TEXT(found, expected);
    check_invariants(list, source, strlen(source));
    CONTEXT("");
    free(found);
    tok_list_free(&list);
}

/* A small generator with a fixed sequence for each seed (xorshift64). */
static inline unsigned random_below(uint64_t *state, unsigned limit)
{
    *state ^= *state << 13;
    *state ^= *state >> 7;
    *state ^= *state << 17;
    return (unsigned)((*state >> 32) % limit);
}

#endif
