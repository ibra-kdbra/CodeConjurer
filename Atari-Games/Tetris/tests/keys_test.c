#include "check.h"
#include "keys.h"
#include "options.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static KeyMap map;

/* Feeds the bytes and returns the keys that come out as letters: L and R move, l and r turn, D is drop,
 * d is down, h hold, p pause, q end, ? help, - unknown. */
static const char *read_keys(KeyReader *reader, const char *bytes, size_t length)
{
    static const char letters[] = {
        [KEY_UNKNOWN] = '-', [KEY_LEFT] = 'L',  [KEY_TURN_LEFT] = 'l',  [KEY_RIGHT] = 'R',
        [KEY_DROP] = 'D',    [KEY_PAUSE] = 'p', [KEY_END] = 'q',        [KEY_TURN_RIGHT] = 'r',
        [KEY_DOWN] = 'd',    [KEY_HOLD] = 'h',  [KEY_HELP] = '?',
    };
    static char keys[64];
    size_t count = 0;
    for (size_t i = 0; i < length; i++) {
        const Key key = keyreader_feed(reader, &map, (unsigned char)bytes[i]);
        if (key != KEY_NONE)
            keys[count++] = letters[key];
    }
    keys[count] = '\0';
    return keys;
}

static const char *fresh(const char *bytes)
{
    KeyReader reader = {AT_START};
    return read_keys(&reader, bytes, strlen(bytes));
}

static void test_table(void)
{
    check_case("the table of keys");
    keymap_set(&map, default_keys);
    CHECK_TEXT(fresh("jkl pq"), "LlRDpq");
    CHECK_TEXT(fresh("adzxsc?h"), "LRlrdh??");
    CHECK_TEXT(fresh("\003"), "q");
    CHECK_TEXT(fresh("JKLPQADZXSCH"), "LlRpqLRlrdh?");
    CHECK_TEXT(fresh("we1/~\t\n"), "-------");
    CHECK_TEXT(fresh("\xC3\xA4j"), "--L");
    CHECK_TEXT(fresh("\033[A\033[B\033[C\033[D"), "rdRL");
    CHECK_TEXT(fresh("\033OA\033OB\033OC\033OD"), "rdRL");
    CHECK_TEXT(fresh("\033[1;2D\033[1;5C"), "LR");
}

static void test_sequences(void)
{
    check_case("bytes one by one and lone Escape");
    KeyReader reader = {AT_START};
    CHECK_TEXT(read_keys(&reader, "\033", 1), "");
    CHECK(keyreader_waiting(&reader));
    CHECK_TEXT(read_keys(&reader, "[", 1), "");
    CHECK(keyreader_waiting(&reader));
    CHECK_TEXT(read_keys(&reader, "D", 1), "L");
    CHECK(!keyreader_waiting(&reader));

    read_keys(&reader, "\033", 1);
    keyreader_give_up(&reader); /* nothing came: a lone Escape */
    CHECK(!keyreader_waiting(&reader));
    CHECK_TEXT(read_keys(&reader, "l", 1), "R");

    CHECK_TEXT(fresh("\033j"), "L");       /* a key right after Escape is not lost */
    CHECK_TEXT(fresh("\033\033[C"), "R");
    CHECK_TEXT(fresh("\033[\003"), "q");   /* Ctrl-C works in the middle of a sequence */
    CHECK_TEXT(fresh("\033[\033[A"), "r");
    CHECK_TEXT(fresh("\033[5~j"), "-L");   /* page up means nothing, the next key counts */
    CHECK_TEXT(fresh("\033[Hj"), "-L");
    CHECK_TEXT(fresh("\033OPj"), "-L");

    check_case("function keys and the number block do not play");
    CHECK_TEXT(fresh("\033[[Aj\033[[Cj\033[[Dj"), "-L-L-L"); /* F1, F3 and F4 of the Linux console */
    CHECK_TEXT(fresh("\033[[\003"), "q");
    CHECK_TEXT(fresh("\033[[\033[D"), "L");
    CHECK_TEXT(fresh("\033Oqj\033Osj\033Oxj"), "-L-L-L"); /* 1, 3 and 8 */
    CHECK_TEXT(fresh("\033O5Dj"), "LL"); /* Ctrl and the left arrow */
}

static void test_other_keys(void)
{
    check_case("other keys");
    CHECK(keymap_set(&map, "hkl.ex") == NULL);
    CHECK_TEXT(fresh("hkl.ex"), "LlRDpq");
    CHECK_TEXT(fresh("jq"), "--");        /* the usual ones are free now */
    CHECK_TEXT(fresh("adzsc?"), "LRldh?"); /* and x no longer turns */
    CHECK_TEXT(fresh("\003"), "q");
    CHECK(keymap_set(&map, "JKLjkl") == NULL);
    CHECK_TEXT(fresh("JKLjkl"), "LlRDpq");

    check_case("wrong strings of keys");
    KeyMap before = map;
    CHECK(keymap_set(&map, "") != NULL);
    CHECK(keymap_set(&map, "jkl p") != NULL);
    CHECK(keymap_set(&map, "jkl pqx") != NULL);
    CHECK_CONTAINS(keymap_set(&map, "jklljq"), "twice");
    CHECK(keymap_set(&map, "jkl p\t") != NULL);
    CHECK(keymap_set(&map, "jkl p\177") != NULL);
    CHECK(keymap_set(&map, "jkl\xC3\xA4q") != NULL);
    CHECK(memcmp(&before, &map, sizeof map) == 0);

    check_case("the key for the help");
    static const struct {
        const char *keys;
        char help;
    } helps[] = {{"jkl pq", '?'}, {"?kl pq", 'h'}, {"hkl pq", '?'}, {"?hl pq", '\0'}};
    for (size_t i = 0; i < sizeof helps / sizeof helps[0]; i++) {
        CHECK(keymap_set(&map, helps[i].keys) == NULL);
        CHECK_NUMBER(keymap_help(&map), helps[i].help);
    }
}

static bool read_arguments(Options *options, const char *const *arguments, char *message, size_t size)
{
    int count = 1;
    char *values[16] = {(char *)"tetris"};
    for (; arguments[count - 1] != NULL; count++)
        values[count] = (char *)arguments[count - 1];
    /* The message goes to standard error; keep it to look at. */
    FILE *capture = tmpfile();
    const int saved = dup(STDERR_FILENO);
    fflush(stderr);
    dup2(fileno(capture), STDERR_FILENO);
    const bool good = options_read(options, count, values);
    fflush(stderr);
    dup2(saved, STDERR_FILENO);
    close(saved);
    rewind(capture);
    const size_t length = fread(message, 1, size - 1, capture);
    message[length] = '\0';
    fclose(capture);
    return good;
}

static void test_options(void)
{
    Options options;
    char message[1024];
    check_case("options");
    setenv("LOGNAME", "mi\033ra", 1);
    setenv("TERM", "xterm", 1);
    unsetenv("NO_COLOR");
    CHECK(read_arguments(&options, (const char *const[]){NULL}, message, sizeof message));
    CHECK_NUMBER(options.level, 1);
    CHECK_TEXT(options.name, "mira");
    CHECK_TEXT(options.keys.classic, "jkl pq");
    CHECK(!options.letters && !options.seed_given);

    CHECK(read_arguments(&options,
                         (const char *const[]){"--level", "20", "--seed=18446744073709551615", "--name", "", "--ascii",
                                               "--scores", "x", NULL},
                         message, sizeof message));
    CHECK_NUMBER(options.level, 20);
    CHECK(options.seed_given && options.seed == UINT64_MAX);
    CHECK_TEXT(options.name, "anonymous");
    CHECK_TEXT(options.scores, "x");
    CHECK(options.letters);

    unsetenv("LOGNAME");
    setenv("USER", "berta", 1);
    setenv("NO_COLOR", "1", 1);
    CHECK(read_arguments(&options, (const char *const[]){NULL}, message, sizeof message));
    CHECK_TEXT(options.name, "berta");
    CHECK(options.letters);
    unsetenv("USER");
    unsetenv("NO_COLOR");
    static const char *const terminals[] = {"dumb", ""};
    for (int i = 0; i < 2; i++) {
        setenv("TERM", terminals[i], 1);
        CHECK(read_arguments(&options, (const char *const[]){NULL}, message, sizeof message));
        CHECK(options.letters);
        CHECK_TEXT(options.name, "anonymous");
    }
    unsetenv("TERM");
    CHECK(read_arguments(&options, (const char *const[]){NULL}, message, sizeof message));
    CHECK(options.letters);

    static const struct {
        const char *arguments[4];
        const char *message;
    } wrong[] = {
        {{"--level", "0", NULL}, "1 to 20"},
        {{"--level", "21", NULL}, "1 to 20"},
        {{"--level", "3x", NULL}, "1 to 20"},
        {{"--level", "-1", NULL}, "1 to 20"},
        {{"--level=", NULL}, "1 to 20"},
        {{"--level", NULL}, "needs a value"},
        {{"--levels", "3", NULL}, "unknown"},
        {{"--seed", "18446744073709551616", NULL}, "--seed"},
        {{"--seed", "-1", NULL}, "--seed"},
        {{"--seed", " 1", NULL}, "--seed"},
        {{"--keys", "jkl", NULL}, "six"},
        {{"--keys", "jjl pq", NULL}, "twice"},
        {{"--scores", "", NULL}, "name of a file"},
        {{"--no-scores", "--show-scores", NULL}, "together"},
        {{"--simulate=j", "--keys", "jkl.pq", NULL}, "clock"},
        {{"play", NULL}, "unknown"},
        {{"-h", NULL}, "unknown"},
    };
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        CHECK(!read_arguments(&options, wrong[i].arguments, message, sizeof message));
        CHECK_CONTAINS(message, wrong[i].message);
        CHECK_CONTAINS(message, "tetris: ");
    }
}

int main(void)
{
    test_table();
    test_sequences();
    test_other_keys();
    test_options();
    return check_finish();
}
