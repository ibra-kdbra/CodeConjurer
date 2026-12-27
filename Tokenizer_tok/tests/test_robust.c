/*
 * What must hold for every input: fuzzing with a fixed seed, allocations that
 * fail, and time that grows with the length of the text and not faster.
 *
 * Usage: test_robust DATA_FOLDER [ROUNDS]
 */
#define _POSIX_C_SOURCE 200809L
#include "samples.h"

#include <time.h>

/* ---- Any bytes ---- */

static const char *const fragments[] = {
    "\"", "'", "\"\"\"", "'''", "`", "/*", "*/", "//", "#", "\\", "\n", "\r", "\r\n", " ", "\t",
    "(", ")", "[", "]", "{", "}", "${", "R\"x(", ")x\"", "u8R\"(", ")\"", "rb'", "f\"", "a", "int",
    "return", "if", "0x", "1.5e", "1_0", "'0", ".", "/", "/=", "?.", "=", "+", "#!", "#define ",
    "#include <", ">", "\\\n", "\\\r\n", "\xEF\xBB\xBF", "\xC3\xA9", "\xFF", "\f", "\\u00e9",
    ",", ";", ":", "@", "$", "=>", "function", "else", "/x/g"
};

static void check_any(const tok_rules *rules, const char *text, size_t length)
{
    tok_list *list = tokenize_bytes(rules, text, length);
    size_t index, size = 0;
    bool same = false;
    char *back = NULL;

    check_invariants(list, text, length);
    CHECK_STATUS(tok_list_check(list, rules, &same, &index), TOK_OK);
    CHECK(same);
    CHECK_STATUS(tok_write_string(list, &back, &size), TOK_OK);
    CHECK_SIZE(size, length);
    CHECK(back != NULL && (length == 0 || memcmp(back, text, length) == 0) && back[length] == 0);
    tok_free(back);
    tok_list_free(&list);
    if (check_failures != 0) {
        size_t i;

        fputs("    text ", stderr);
        for (i = 0; i < length && i < 300; i++)
            fprintf(stderr, text[i] >= ' ' && text[i] <= '~' ? "%c" : "\\x%02x",
                    (unsigned char)text[i]);
        fputc('\n', stderr);
        exit(1);
    }
}

static size_t make_bytes(uint64_t *state, char *text)
{
    size_t length = random_below(state, 60), i;

    for (i = 0; i < length; i++)
        text[i] = (char)random_below(state, 256);
    return length;
}

static size_t make_fragments(uint64_t *state, char *text)
{
    size_t length = 0, count = random_below(state, 25), i;

    for (i = 0; i < count; i++) {
        const char *piece = fragments[random_below(state, TOK_COUNT(fragments))];

        memcpy(text + length, piece, strlen(piece));
        length += strlen(piece);
    }
    return length;
}

/* A piece of a sample with a few places changed. */
static size_t make_mutant(uint64_t *state, char *text, const char *sample, size_t sample_length)
{
    size_t start = random_below(state, (unsigned)sample_length);
    size_t length = random_below(state, 400), changes = random_below(state, 6), i;

    if (length > sample_length - start)
        length = sample_length - start;
    memcpy(text, sample + start, length);
    for (i = 0; i < changes && length > 0; i++) {
        size_t at = random_below(state, (unsigned)length);

        switch (random_below(state, 3)) {
        case 0:
            text[at] = (char)random_below(state, 256);
            break;
        case 1:
            memmove(text + at, text + at + 1, length - at - 1);
            length--;
            break;
        default: {
            const char *piece = fragments[random_below(state, TOK_COUNT(fragments))];

            memmove(text + at + strlen(piece), text + at, length - at);
            memcpy(text + at, piece, strlen(piece));
            length += strlen(piece);
            break;
        }
        }
    }
    return length;
}

static void test_any_text(const char *folder, int rounds)
{
    char text[2000];
    size_t s, i;

    for (s = 0; s < TOK_COUNT(samples); s++) {
        tok_rules *rules = rules_of(tok_language_by_name(samples[s].language));
        uint64_t state = 20240 + s;
        size_t length;
        char *sample = read_sample(folder, samples[s].file, "", &length);
        int round;

        CONTEXT(samples[s].language);
        for (i = 0; i <= length; i++)
            check_any(rules, sample, i);
        for (round = 0; round < rounds; round++) {
            check_any(rules, text, make_bytes(&state, text));
            check_any(rules, text, make_fragments(&state, text));
            check_any(rules, text, make_mutant(&state, text, sample, length));
        }
        free(sample);
        tok_rules_free(&rules);
    }
    CONTEXT("");
}

/* Random edits on random lists; searching must be safe whatever they hold. */
static void test_any_list(void)
{
    uint64_t state = 99;
    char text[2000];
    int round;

    for (round = 0; round < 1500; round++) {
        tok_rules *rules = rules_of(tok_language_at((size_t)round % tok_language_count()));
        tok_list *list = tokenize_bytes(rules, text, make_fragments(&state, text));
        size_t i, found = 0, back = 0, count;
        bool same = false;
        char *joined = NULL, *again = NULL;

        for (i = 0; i < 5; i++) {
            const char *piece = fragments[random_below(&state, TOK_COUNT(fragments))];
            size_t at = random_below(&state, (unsigned)tok_count(list) + 1);
            tok_type type = (tok_type)random_below(&state, TOK_TYPE_COUNT);

            CHECK_STATUS(tok_insert(list, at, type, piece, strlen(piece)), TOK_OK);
            CHECK_STATUS(tok_delete(list, random_below(&state, (unsigned)tok_count(list)), 1),
                         TOK_OK);
        }
        count = tok_count(list);
        for (i = 0; i < count; i++) {
            tok_status status = tok_find_partner(list, i, &found);

            if (status == TOK_OK) {
                CHECK_STATUS(tok_find_partner(list, found, &back), TOK_OK);
                CHECK_SIZE(back, i);
            } else {
                CHECK_STATUS(status, TOK_NOT_FOUND);
            }
            status = tok_find_level(list, i, TOK_ANY, ",", 1, &found);
            CHECK(status == TOK_OK || status == TOK_NOT_FOUND);
            CHECK(status != TOK_OK || (found >= i && found < count));
        }
        /* If the check says yes, tokenizing the text gives the same number. */
        CHECK_STATUS(tok_list_check(list, rules, &same, NULL), TOK_OK);
        CHECK_STATUS(tok_write_string(list, &joined, &i), TOK_OK);
        if (same) {
            tok_list *second = tokenize_bytes(rules, joined, i);

            CHECK_SIZE(tok_count(second), count);
            CHECK_STATUS(tok_write_string(second, &again, NULL), TOK_OK);
            CHECK(memcmp(joined, again, i) == 0);
            tok_list_free(&second);
        }
        tok_free(joined);
        tok_free(again);
        tok_list_free(&list);
        tok_rules_free(&rules);
    }
}

/* ---- Memory that runs out ---- */

/* Fails from the request number `fail_at` on, and counts what is in use. */
typedef struct test_heap {
    size_t requests, fail_at, blocks;
} test_heap;

static void *heap_resize(void *context, void *block, size_t size)
{
    test_heap *heap = context;
    void *result;

    if (size == 0) {
        if (block != NULL)
            heap->blocks--;
        free(block);
        return NULL;
    }
    if (++heap->requests >= heap->fail_at)
        return NULL;
    result = check_memory(realloc(block, size));
    if (block == NULL)
        heap->blocks++;
    return result;
}

/* Does a bit of everything. Returns whether all of it worked. */
static bool work(test_heap *heap, const tok_language *language, const char *text, size_t length)
{
    tok_allocator allocator = { heap_resize, heap };
    tok_rules *rules = (tok_rules *)heap;
    tok_list *list = (tok_list *)heap;
    tok_status status = tok_rules_new(language, &allocator, &rules, NULL);
    bool all = true;
    size_t count, i;

#define STEP(call)                                                                           \
    do {                                                                                     \
        tok_status status_ = (call);                                                         \
        CHECK(status_ == TOK_OK || status_ == TOK_NOT_FOUND || status_ == TOK_ERR_MEMORY);   \
        if (status_ == TOK_ERR_MEMORY)                                                       \
            all = false;                                                                     \
    } while (0)

    if (status != TOK_OK) {
        CHECK_STATUS(status, TOK_ERR_MEMORY);
        CHECK(rules == NULL);
        return false;
    }
    status = tok_tokenize(rules, text, length, &allocator, &list);
    if (status != TOK_OK) {
        CHECK_STATUS(status, TOK_ERR_MEMORY);
        CHECK(list == NULL);
        tok_rules_free(&rules);
        return false;
    }
    count = tok_count(list);
    check_invariants(list, text, length);
    for (i = 0; i < 40; i++) {
        size_t before = tok_count(list);

        /* The list is shorter than i only after failures. */
        status = tok_insert(list, i < before ? i : before, TOK_NUMBER, "12345", 5);
        CHECK_SIZE(tok_count(list), before + (status == TOK_OK));
        STEP(status);
        STEP(tok_append(list, TOK_NUMBER, "6", 1));
    }
    if (tok_count(list) == count + 80) {
        tok_token t;

        status = tok_replace(list, 0, TOK_VARIABLE, "abcdefghijklmnopq", 17);
        STEP(status);
        CHECK_STATUS(tok_get(list, 0, &t), TOK_OK);
        CHECK_TEXT(t.text, status == TOK_OK ? "abcdefghijklmnopq" : "12345");
        CHECK_STATUS(tok_delete(list, 0, 40), TOK_OK);
        CHECK_STATUS(tok_delete(list, count, 40), TOK_OK);
        CHECK_STATUS(tok_list_renumber(list), TOK_OK);
        check_invariants(list, text, length);
    }
    if (tok_count(list) == count) {
        char *joined = NULL;
        bool same = false;
        size_t index;

        STEP(tok_list_check(list, rules, &same, NULL));
        STEP(tok_write_string(list, &joined, NULL));
        tok_free(joined);
        STEP(tok_find_partner(list, 0, &index));
        STEP(tok_find_level(list, 0, TOK_ANY, ",", 1, &index));
    }
#undef STEP
    tok_list_free(&list);
    tok_rules_free(&rules);
    return all;
}

static void test_no_memory(void)
{
    static const char *const texts[] = {
        "((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((((a,b))))",
        "R\"(a)\" /*x*/ f(1.5e3) `a${`b${c}`}` x = /a/ + 'abc' // d\n#define A 1 // b\n\"open",
    };
    size_t l, t;

    for (l = 0; l < tok_language_count(); l++) {
        for (t = 0; t < TOK_COUNT(texts); t++) {
            test_heap heap = { 0, 0, 0 };
            bool all = false;

            CONTEXT(tok_language_at(l)->name);
            while (!all && heap.fail_at < 5000) {
                heap.requests = 0;
                heap.fail_at++;
                all = work(&heap, tok_language_at(l), texts[t], strlen(texts[t]));
                CHECK_SIZE(heap.blocks, 0);
                if (check_failures != 0)
                    return;
            }
            CHECK(all);
            CHECK(heap.fail_at > 10);
        }
    }
    CONTEXT("");
}

/* ---- Time ---- */

static double seconds(void)
{
    struct timespec now;

    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &now);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

/* A text of at least `length` bytes: first once, then unit again and again. */
static double time_text(const tok_rules *rules, const char *first, const char *unit, size_t length)
{
    size_t used = strlen(first), step = strlen(unit);
    char *text = check_memory(malloc(length + used + step));
    double best = 1e9;
    int round;

    memcpy(text, first, used);
    while (used < length) {
        memcpy(text + used, unit, step);
        used += step;
    }
    for (round = 0; round < 3; round++) {
        tok_list *list = NULL;
        double start = seconds(), needed;

        CHECK_STATUS(tok_tokenize(rules, text, used, NULL, &list), TOK_OK);
        needed = seconds() - start;
        if (needed < best)
            best = needed;
        tok_list_free(&list);
    }
    free(text);
    return best;
}

/* Eight times the text may take 8 times as long; 64 times would be quadratic.
 * Times below a thousandth of a second are not worth comparing. */
static void test_time(void)
{
    static const struct {
        const char *language, *first, *unit;
    } rows[] = {
        { "c", "", "/*a" },
        { "c", "", "/*a\n" },
        { "c", "", "\"a" },
        { "c", "", "\"a\n" },
        { "c", "", "'" },
        { "c", "", "(" },
        { "c", "", "([{" },
        { "c", "", "a" },
        { "c", "", "a " },
        { "c", "", "a/**/" },
        { "c", "", " " },
        { "c", "", "\n" },
        { "c", "", "\\\n" },
        { "c", "", "\\" },
        { "c", "", "1" },
        { "c", "", "1'" },
        { "c", "", "1e+" },
        { "c", "", "#define A \\\n" },
        { "c", "#", "\"/*\\\"" },
        { "c", "#", " /**/" },
        { "c", "#include ", "<" },
        { "c", "#", "include <" },
        { "c", "", "#include <\n" },
        { "c", "", "\xFF" },
        { "c", "", "@" },
        { "c", "", "\\u00e9" },
        { "cpp", "", "R\"(" },
        { "cpp", "", "R\"a(" },
        { "cpp", "", "R\"abcdefghijklmnop" },
        { "cpp", "#define A ", "R\"(" },
        { "cpp", "R\"abcdefghijklmnop(", ")abcdefghijklmno" },
        { "cpp", "", "1'0_a" },
        { "python", "", "'''a" },
        { "python", "", "\"\"\"\\" },
        { "python", "", "rb" },
        { "python", "", "1_" },
        { "python", "", "0x" },
        { "python", "", "1if" },
        { "javascript", "", "`" },
        { "javascript", "", "`${" },
        { "javascript", "", "`${{" },
        { "javascript", "", "/[" },
        { "javascript", "", "/a\n" },
        { "javascript", "", "= /a" },
        { "javascript", "", "if(" },
        { "javascript", "", "if(a)/b/" },
        { "javascript", "", "{" },
        { "javascript", "", "?." },
        { "javascript", "", "#" },
        { "javascript", "", "1_" },
        { "javascript", "", "\\u{" },
    };
    const size_t small = 40000;
    size_t i;

    for (i = 0; i < TOK_COUNT(rows); i++) {
        tok_rules *rules = rules_of(tok_language_by_name(rows[i].language));
        double one = time_text(rules, rows[i].first, rows[i].unit, small);
        double eight = time_text(rules, rows[i].first, rows[i].unit, 8 * small);

        CONTEXT(rows[i].unit);
        if (one < 1e-3)
            one = 1e-3;
        CHECK(eight < 24 * one);
        if (check_failures != 0) {
            fprintf(stderr, "    %s: %.4f s, then %.4f s\n", rows[i].language, one, eight);
            exit(1);
        }
        tok_rules_free(&rules);
    }
    CONTEXT("");
}

/* Many edits in a row must be affordable, and deep nesting harmless. */
static void test_long_lists(void)
{
    const size_t many = 300000;
    double start = seconds();
    tok_list *list = NULL;
    size_t i, found = 0;
    tok_token t;

    CHECK_STATUS(tok_list_new(NULL, &list), TOK_OK);
    for (i = 0; i < many; i++)
        CHECK_STATUS(tok_append(list, TOK_SEPARATOR, i < many / 2 ? "(" : ")", 1), TOK_OK);
    for (i = 0; i < many; i++)
        CHECK_STATUS(tok_replace(list, (i * 7919) % many, TOK_SEPARATOR,
                                 (i * 7919) % many < many / 2 ? "(" : ")", 1), TOK_OK);
    CHECK_STATUS(tok_find_partner(list, 0, &found), TOK_OK);
    CHECK_SIZE(found, many - 1);
    CHECK_STATUS(tok_find_partner(list, many - 1, &found), TOK_OK);
    CHECK_SIZE(found, 0);
    CHECK_STATUS(tok_find_level(list, 0, TOK_ANY, ")", 1, &found), TOK_OK);
    CHECK_SIZE(found, many - 1);
    /* Insert and delete near one place, as when a file is edited. */
    for (i = 0; i < many; i++)
        CHECK_STATUS(tok_insert(list, many / 2 + i, TOK_NUMBER, "1", 1), TOK_OK);
    for (i = 0; i < many; i++)
        CHECK_STATUS(tok_delete(list, many / 2, 1), TOK_OK);
    CHECK_SIZE(tok_count(list), many);
    CHECK_STATUS(tok_get(list, many / 2, &t), TOK_OK);
    CHECK_TEXT(t.text, ")");
    tok_list_free(&list);
    CHECK(seconds() - start < 20.0);
}

int main(int argc, char **argv)
{
    int rounds = argc > 2 ? atoi(argv[2]) : 3000;

    if (argc < 2 || argc > 3) {
        fprintf(stderr, "usage: %s DATA_FOLDER [ROUNDS]\n", argv[0]);
        return 2;
    }
    test_any_text(argv[1], rounds);
    test_any_list();
    test_no_memory();
    test_time();
    test_long_lists();
    return check_result();
}
