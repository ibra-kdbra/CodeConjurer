/* Random input, failing allocations, running time and threads. */
#define _POSIX_C_SOURCE 200809L
#include "check.h"

#include <pthread.h>
#include <time.h>

/* ---- Random input ---- */

/* Every column must be in its line or right behind it. */
static void check_positions(const k2v_doc *doc, const char *text, size_t size)
{
    size_t line = 1, start = 0, i;
    k2v_diagnostic d;

    if (size >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0)
        start = 3;
    for (i = 0; k2v_diagnostic_at(doc, i, &d) == K2V_OK; i++) {
        const char *end;
        size_t length;

        CHECK(d.line >= line && d.column >= 1);
        while (line < d.line) {
            end = memchr(text + start, '\n', size - start);
            CHECK(end != NULL);
            if (end == NULL)
                return;
            start = (size_t)(end - text) + 1;
            line++;
        }
        end = memchr(text + start, '\n', size - start);
        length = end == NULL ? size - start : (size_t)(end - text) - start;
        CHECK(d.column <= length + 1);
    }
}

/* Loads, writes back, changes, removes and loads again. */
static void exercise(const char *text, size_t size)
{
    k2v_doc *doc = load_bytes(text, size), *again;
    k2v_cursor cursor = K2V_CURSOR_INIT;
    k2v_entry entry;
    char *written = NULL;
    size_t length = 0, keys = 0;
    k2v_doc *other;

    CHECK_STATUS(k2v_new(NULL, &other), K2V_OK);
    check_written(doc, text, size);
    check_positions(doc, text, size);
    while (k2v_next(doc, &cursor, &entry)) {
        size_t line = 0;

        keys++;
        CHECK(k2v_has(doc, entry.key));
        CHECK_STATUS(k2v_get_line(doc, entry.key, &line), K2V_OK);
        CHECK_SIZE(line, entry.line);
        /* A key that can be read can also be written to another file. */
        CHECK_STATUS(k2v_set_string(other, entry.key, "1"), K2V_OK);
    }
    CHECK_SIZE(keys, k2v_key_count(doc));
    CHECK_SIZE(keys, k2v_key_count(other));
    k2v_doc_free(other);

    cursor = (k2v_cursor)K2V_CURSOR_INIT;
    if (k2v_next(doc, &cursor, &entry)) {
        char *key = check_memory(malloc(strlen(entry.key) + 1));

        strcpy(key, entry.key);
        CHECK_STATUS(k2v_set_string(doc, key, "changed"), K2V_OK);
        CHECK_STATUS(k2v_set_string(doc, "added", "1"), K2V_OK);
        CHECK_STATUS(k2v_write(doc, &written, &length), K2V_OK);
        again = load_bytes(written, length);
        CHECK_SIZE(k2v_key_count(again), k2v_key_count(doc));
        CHECK_TEXT(k2v_string_or(again, "added", "?"), "1");
        if (strcmp(key, "added") != 0)
            CHECK_TEXT(k2v_string_or(again, key, "?"), "changed");
        k2v_doc_free(again);
        k2v_free(written);

        CHECK_STATUS(k2v_remove(doc, key, NULL), K2V_OK);
        CHECK_STATUS(k2v_write(doc, &written, &length), K2V_OK);
        again = load_bytes(written, length);
        CHECK(!k2v_has(again, key));
        CHECK_SIZE(k2v_key_count(again), k2v_key_count(doc));
        k2v_doc_free(again);
        k2v_free(written);
        free(key);
    }
    k2v_doc_free(doc);
}

static void test_random_input(void)
{
    static const char valid[] = "\xEF\xBB\xBF# comment\r\nname=\"a \\\"b\\\"\"\r\n\r\n"
                                "  list = [ \"1\" , \"x,y\", \"[z]\" ]  \r\nname=\"again\"\r\n"
                                "\tkey\\==\"\"\nnumbers=[\"1\",\"2\"]\njunk\nempty=[]\nlast=\"1\"";
    static const char meaning[] = "ab=\"\"\"\\[], #\t\r\n\n\n'\0";
    uint64_t state = 1;
    char text[256];
    int i;

    for (i = 0; i < 30000; i++) {
        size_t size = random_below(&state, 40), j;

        for (j = 0; j < size; j++)
            text[j] = i % 3 == 0 ? (char)random_below(&state, 256)
                                 : meaning[random_below(&state, sizeof meaning - 1)];
        exercise(text, size);
    }
    for (i = 0; i < 30000; i++) {
        size_t size = sizeof valid - 1;
        unsigned changes = 1 + random_below(&state, 4);

        memcpy(text, valid, size);
        while (changes-- > 0 && size > 1) {
            size_t at = random_below(&state, (unsigned)size);

            switch (random_below(&state, 3)) {
            case 0: /* replace */
                text[at] = meaning[random_below(&state, sizeof meaning - 1)];
                break;
            case 1: /* delete */
                memmove(text + at, text + at + 1, size - at - 1);
                size--;
                break;
            default: /* insert */
                memmove(text + at + 1, text + at, size - at);
                text[at] = meaning[random_below(&state, sizeof meaning - 1)];
                size++;
                break;
            }
        }
        exercise(text, size);
    }
    for (i = 0; i < (int)sizeof valid; i++)
        exercise(valid, (size_t)i);
}

/* ---- Failing allocations ---- */

typedef struct counted_memory {
    size_t live;      /* blocks in use */
    size_t countdown; /* the allocation that fails; 0: none */
} counted_memory;

static void *counted_resize(void *context, void *block, size_t size)
{
    counted_memory *memory = context;

    if (size == 0) {
        free(block);
        memory->live--;
        return NULL;
    }
    if (memory->countdown != 0 && --memory->countdown == 0)
        return NULL;
    if (block == NULL)
        memory->live++;
    return realloc(block, size);
}

/* One round of everything that allocates. Returns false if something failed;
 * the document must then be as it was before that step. */
static bool all_steps(const k2v_allocator *allocator)
{
    static const char file[] = "a=\"1\"\njunk\nb=[\"x\",\"y\"]\na=\"2\"\nc =\"\"";
    static const char *const items[] = { "p", "q" };
    static const double numbers[] = { 0.5, 2 };
    k2v_options options = { false, allocator, 0 };
    k2v_doc *doc = NULL;
    k2v_error error;
    bool good = true;
    int step;

    if (k2v_load(file, sizeof file - 1, &options, &doc, &error) != K2V_OK) {
        CHECK_STATUS(error.status, K2V_ERR_MEMORY);
        CHECK(doc == NULL);
        return false;
    }
    for (step = 0; step < 11 && good; step++) {
        char *before = NULL, *text = NULL, **list = NULL;
        size_t before_length = 0, count;
        k2v_status status = k2v_write(doc, &before, &before_length);

        if (status == K2V_OK) {
            switch (step) {
            case 0: status = k2v_set_string(doc, "a", "a longer value than before"); break;
            case 1: status = k2v_set_string(doc, "new", "x"); break;
            case 2: status = k2v_set_encoded(doc, "e", "x\n\"y\""); break;
            case 3: status = k2v_set_strings(doc, "b", items, 2); break;
            case 4: status = k2v_set_doubles(doc, "d", numbers, 2); break;
            case 5: status = k2v_add_comment(doc, "one\ntwo"); break;
            case 6: status = k2v_copy_string(doc, "a", &text); break;
            case 7: status = k2v_get_decoded(doc, "a", &text, NULL); break;
            case 8: status = k2v_copy_strings(doc, "b", &list, &count); break;
            case 9: status = k2v_save_file(doc, "/dev/null", NULL); break;
            default:
                status = k2v_save_file(doc, "saved.k2v", NULL);
                CHECK((remove("saved.k2v") == 0) == (status == K2V_OK));
                break;
            }
        }
        if (status != K2V_OK) {
            counted_memory *memory = allocator->context;

            CHECK_STATUS(status, K2V_ERR_MEMORY);
            CHECK(text == NULL && list == NULL);
            memory->countdown = 0;
            if (before != NULL)
                check_written(doc, before, before_length);
            good = false;
        }
        k2v_free(before);
        k2v_free(text);
        k2v_free(list);
    }
    k2v_doc_free(doc);
    return good;
}

static void test_failing_memory(void)
{
    counted_memory memory = { 0, 0 };
    k2v_allocator allocator = { counted_resize, &memory };
    size_t fail_at;

    for (fail_at = 1; fail_at < 1000; fail_at++) {
        bool good;

        memory.countdown = fail_at;
        good = all_steps(&allocator);
        CHECK_SIZE(memory.live, 0);
        if (good)
            break;
    }
    CHECK(fail_at > 20 && fail_at < 1000);
}

/* ---- Running time ---- */

static double seconds(void)
{
    struct timespec now;

    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &now);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

typedef size_t (*line_maker)(char *out, size_t i);

static size_t plain_line(char *out, size_t i)
{
    return (size_t)sprintf(out, "key%zu=\"%zu\"\n", i, i);
}

static size_t same_line(char *out, size_t i)
{
    return (size_t)sprintf(out, "key=\"%zu\"\n", i);
}

static size_t bad_line(char *out, size_t i)
{
    return (size_t)sprintf(out, "a%zu=[\"\n", i);
}

/* Keys whose first difference comes late and at a different place each time. */
static size_t staircase_line(char *out, size_t i)
{
    size_t depth = i % 40;

    memset(out, 'x', depth);
    return depth + (size_t)sprintf(out + depth, "y%zu=\"1\"\n", i);
}

/* Time to load a file of so many lines, look all keys up and remove some. */
static double time_file(line_maker make, size_t lines)
{
    char *text = check_memory(malloc(lines * 80));
    size_t size = 0, i, found = 0;
    k2v_cursor cursor = K2V_CURSOR_INIT;
    k2v_entry entry;
    k2v_doc *doc = NULL;
    double start;

    for (i = 0; i < lines; i++)
        size += make(text + size, i);
    start = seconds();
    CHECK_STATUS(k2v_load(text, size, NULL, &doc, NULL), K2V_OK);
    while (k2v_next(doc, &cursor, &entry))
        found += k2v_has(doc, entry.key);
    CHECK_SIZE(found, k2v_key_count(doc));
    for (i = 0; i < lines; i++) {
        char key[80];

        snprintf(key, sizeof key, "key%zu", i);
        k2v_remove(doc, key, NULL);
    }
    start = seconds() - start;
    k2v_doc_free(doc);
    free(text);
    return start;
}

static double best_time(line_maker make, size_t lines)
{
    double best = time_file(make, lines);
    int i;

    for (i = 0; i < 2; i++) {
        double again = time_file(make, lines);

        best = again < best ? again : best;
    }
    return best;
}

static void test_scaling(void)
{
    static const struct {
        const char *name;
        line_maker make;
    } shapes[] = { { "different keys", plain_line },
                   { "one key", same_line },
                   { "malformed lines", bad_line },
                   { "keys with common beginnings", staircase_line } };
    size_t i;

    for (i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
        /* 8 times the input: 8 times the work if linear, 64 if quadratic. */
        double small = best_time(shapes[i].make, 4000), large = best_time(shapes[i].make, 32000);

        CONTEXT(shapes[i].name);
        if (large > 0.02 && large > 28 * small) {
            CHECK(!"loading and looking up take more than linear time");
            fprintf(stderr, "    %g s and %g s\n", small, large);
        }
    }
    CONTEXT("");
}

/* One key, one value and one array of a megabyte. */
static void test_long_parts(void)
{
    size_t length = 1000000, i, count = 0;
    char *text = check_memory(malloc(3 * length + 100)), *to = text;
    k2v_doc *doc;
    const char *value = NULL;
    size_t value_length = 0;

    memset(to, 'k', length);
    to += length;
    to += sprintf(to, "=\"");
    memset(to, 'v', length);
    to += length;
    to += sprintf(to, "\"\nlist=[\"0\"");
    for (i = 1; i < length / 4; i++)
        to += sprintf(to, ",\"%c\"", 'a' + (int)(i % 26));
    to += sprintf(to, "]\n");
    doc = load_bytes(text, (size_t)(to - text));
    text[length] = '\0';
    CHECK_STATUS(k2v_get_string(doc, text, &value, &value_length), K2V_OK);
    CHECK_SIZE(value_length, length);
    CHECK_STATUS(k2v_get_count(doc, "list", &count), K2V_OK);
    CHECK_SIZE(count, length / 4);
    CHECK_STATUS(k2v_get_item(doc, "list", 25, &value, NULL), K2V_OK);
    CHECK_TEXT(value, "z");
    k2v_doc_free(doc);
    free(text);
}

/* ---- Threads ---- */

static void *read_everything(void *argument)
{
    const k2v_doc *doc = argument;
    size_t *sum = check_memory(calloc(1, sizeof *sum));
    int round, i;

    for (round = 0; round < 200; round++) {
        k2v_cursor cursor = K2V_CURSOR_INIT;
        k2v_entry entry;
        char *text = NULL;

        while (k2v_next(doc, &cursor, &entry))
            *sum += entry.line;
        for (i = 0; i < 50; i++) {
            char key[16];

            snprintf(key, sizeof key, "key%d", i);
            *sum += (size_t)k2v_double_or(doc, key, 0) + (size_t)k2v_int_or(doc, key, 0);
        }
        if (k2v_write(doc, &text, NULL) == K2V_OK)
            *sum += strlen(text);
        k2v_free(text);
    }
    return sum;
}

static void test_threads(void)
{
    enum { THREADS = 4 };
    pthread_t threads[THREADS];
    size_t *sums[THREADS];
    k2v_doc *doc;
    int i;

    k2v_new(NULL, &doc);
    for (i = 0; i < 50; i++) {
        char key[16];

        snprintf(key, sizeof key, "key%d", i);
        CHECK_STATUS(k2v_set_int64(doc, key, i), K2V_OK);
    }
    CHECK_STATUS(k2v_remove(doc, "key7", NULL), K2V_OK);
    for (i = 0; i < THREADS; i++)
        CHECK(pthread_create(&threads[i], NULL, read_everything, doc) == 0);
    for (i = 0; i < THREADS; i++) {
        void *result = NULL;

        CHECK(pthread_join(threads[i], &result) == 0);
        sums[i] = result;
    }
    for (i = 0; i < THREADS; i++) {
        CHECK_SIZE(*sums[i], *sums[0]);
        if (i > 0)
            free(sums[i]);
    }
    free(sums[0]);
    k2v_doc_free(doc);
}

int main(void)
{
    test_random_input();
    test_failing_memory();
    test_scaling();
    test_long_parts();
    test_threads();
    return check_result();
}
