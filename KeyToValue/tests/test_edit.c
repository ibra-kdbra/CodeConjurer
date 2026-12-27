/* Changing documents and writing them back. */
#define _POSIX_C_SOURCE 200809L
#include "check.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---- Edits compared as whole files ---- */

typedef struct edit_row {
    const char *before;
    const char *key, *value; /* value NULL: remove */
    const char *after;
} edit_row;

static const edit_row edits[] = {
    /* Only the bytes of the value change. */
    { "# c\n  a =  \"1\"  \n\nb=\"2\"\n", "a", "new", "# c\n  a =  \"new\"  \n\nb=\"2\"\n" },
    { "a=\"1\"", "a", "2", "a=\"2\"" },
    { "a=[\"1\", \"2\"] \r\nb=\"\"\r\n", "a", "x", "a=\"x\" \r\nb=\"\"\r\n" },
    { "\xEF\xBB\xBF" "a=\"1\"\n", "a", "2", "\xEF\xBB\xBF" "a=\"2\"\n" },
    { "a=\"1\"\na=\"2\"\n", "a", "3", "a=\"3\"\na=\"2\"\n" },
    { "a=x\na=\"2\"\n", "a", "3", "a=x\na=\"3\"\n" },
    { "a\\\\ =\"1\"\n", "a\\\\", "2", "a\\\\ =\"2\"\n" },
    { "a\\ =\"1\"\n", "a", "2", "a\\ =\"1\"\na=\"2\"\n" },
    /* New keys. */
    { "", "a", "1", "a=\"1\"\n" },
    { "\xEF\xBB\xBF", "a", "1", "\xEF\xBB\xBF" "a=\"1\"\n" },
    { "# c", "a", "1", "# c\na=\"1\"\n" },
    { "x=\"1\"\r\ny=\"2\"", "a", "1", "x=\"1\"\r\ny=\"2\"\r\na=\"1\"\r\n" },
    { "x=\"1\"\n\n", "a", "1", "x=\"1\"\n\na=\"1\"\n" },
    { "a=1\n", "a", "1", "a=1\na=\"1\"\n" },
    /* The CR is part of a malformed line and must not end it now. */
    { "a=\"old\"\r", "a", "1", "a=\"old\"\r\r\na=\"1\"\n" },
    /* Removing. */
    { "# c\na=\"1\"\n# d\n", "a", NULL, "# c\n# d\n" },
    { "a=\"1\"\nb=\"2\"\n a = [\"3\"]\r\na=x\na=\"4\"", "a", NULL, "b=\"2\"\na=x\n" },
    { "a=\"1\"", "a", NULL, "" },
    { "a\\\\ =\"1\"\na\\ =\"1\"\n", "a\\\\", NULL, "a\\ =\"1\"\n" },
    { "\xEF\xBB\xBF" "a=\"1\"\n", "a", NULL, "\xEF\xBB\xBF" },
};

static void test_edits(void)
{
    size_t i;

    for (i = 0; i < sizeof edits / sizeof edits[0]; i++) {
        const edit_row *row = &edits[i];
        k2v_doc *doc = load_text(row->before), *again;

        CONTEXT(row->after);
        if (row->value != NULL)
            CHECK_STATUS(k2v_set_string(doc, row->key, row->value), K2V_OK);
        else
            CHECK_STATUS(k2v_remove(doc, row->key, NULL), K2V_OK);
        CHECK_WRITTEN(doc, row->after);
        again = load_text(row->after);
        CHECK_SIZE(k2v_key_count(doc), k2v_key_count(again));
        CHECK_TEXT(k2v_string_or(doc, row->key, "none"), k2v_string_or(again, row->key, "none"));
        CHECK_TEXT(k2v_string_or(again, row->key, "none"),
                   row->value != NULL ? row->value : "none");
        k2v_doc_free(again);
        k2v_doc_free(doc);
    }
    CONTEXT("");
}

static void test_types(void)
{
    static const char *const words[] = { "a,b", "[c]" };
    static const int ints[] = { 1234567890, -123456789, INT_MIN, INT_MAX, 0 };
    static const int64_t wide[] = { INT64_MIN, INT64_MAX };
    static const double real[] = { 0.0000001, -2.5, 1e300 };
    int back[5] = { 0 };
    int64_t wide_back[2] = { 0 };
    double real_back[3] = { 0 };
    size_t count = 0;
    k2v_doc *doc, *again;
    char *text = NULL;

    CHECK_STATUS(k2v_new(NULL, &doc), K2V_OK);
    CHECK_WRITTEN(doc, "");
    CHECK_STATUS(k2v_set_string(doc, "s", "x y"), K2V_OK);
    CHECK_STATUS(k2v_set_encoded(doc, "e", "a\"b\n"), K2V_OK);
    CHECK_STATUS(k2v_set_int64(doc, "i", INT64_MIN), K2V_OK);
    CHECK_STATUS(k2v_set_double(doc, "d", 0.0000001), K2V_OK);
    CHECK_STATUS(k2v_set_bool(doc, "t", true), K2V_OK);
    CHECK_STATUS(k2v_set_bool(doc, "f", false), K2V_OK);
    CHECK_STATUS(k2v_set_strings(doc, "as", words, 2), K2V_OK);
    CHECK_STATUS(k2v_set_ints(doc, "ai", ints, 5), K2V_OK);
    CHECK_STATUS(k2v_set_int64s(doc, "aw", wide, 2), K2V_OK);
    CHECK_STATUS(k2v_set_doubles(doc, "ad", real, 3), K2V_OK);
    CHECK_STATUS(k2v_set_strings(doc, "none", NULL, 0), K2V_OK);
    CHECK_STATUS(k2v_add_comment(doc, "one\ntwo\r\n\rlast\n"), K2V_OK);
    CHECK_STATUS(k2v_add_comment(doc, ""), K2V_OK);
    CHECK_STATUS(k2v_set_string(doc, "z", ""), K2V_OK);
    CHECK_WRITTEN(doc, "s=\"x y\"\n"
                       "e=\"a\\\"b\\n\"\n"
                       "i=\"-9223372036854775808\"\n"
                       "d=\"1e-7\"\n"
                       "t=\"true\"\n"
                       "f=\"false\"\n"
                       "as=[\"a,b\",\"[c]\"]\n"
                       "ai=[\"1234567890\",\"-123456789\",\"-2147483648\",\"2147483647\",\"0\"]\n"
                       "aw=[\"-9223372036854775808\",\"9223372036854775807\"]\n"
                       "ad=[\"1e-7\",\"-2.5\",\"1e300\"]\n"
                       "none=[]\n"
                       "# one\n# two\n#\n# last\n"
                       "#\n"
                       "z=\"\"\n");
    CHECK_STATUS(k2v_write(doc, &text, NULL), K2V_OK);
    again = load_text(text);
    k2v_free(text);
    CHECK_SIZE(k2v_diagnostic_count(again), 0);
    CHECK_STATUS(k2v_get_ints(again, "ai", back, 5, &count, NULL), K2V_OK);
    CHECK(count == 5 && memcmp(back, ints, sizeof back) == 0);
    CHECK_STATUS(k2v_get_int64s(again, "aw", wide_back, 2, &count, NULL), K2V_OK);
    CHECK(count == 2 && memcmp(wide_back, wide, sizeof wide) == 0);
    CHECK_STATUS(k2v_get_doubles(again, "ad", real_back, 3, &count, NULL), K2V_OK);
    CHECK(count == 3 && real_back[0] == real[0] && real_back[1] == real[1] &&
          real_back[2] == real[2]);
    CHECK_STATUS(k2v_get_line(again, "z", &count), K2V_OK);
    CHECK_SIZE(count, 17);
    CHECK_STATUS(k2v_get_line(doc, "z", &count), K2V_OK);
    CHECK_SIZE(count, 17);
    k2v_doc_free(again);

    /* An array may take the place of a scalar and the reverse. */
    CHECK_STATUS(k2v_set_strings(doc, "s", words, 2), K2V_OK);
    CHECK_STATUS(k2v_get_count(doc, "s", &count), K2V_OK);
    CHECK_SIZE(count, 2);
    CHECK_STATUS(k2v_set_int64(doc, "s", 5), K2V_OK);
    CHECK_TEXT(k2v_string_or(doc, "s", "?"), "5");
    k2v_doc_free(doc);
}

/* Values may come from the document that is being changed. */
static void test_own_text(void)
{
    k2v_doc *doc = load_text("a=\"one\"\nb=\"two\"\n");
    k2v_cursor cursor = K2V_CURSOR_INIT;
    k2v_entry entry;

    CHECK_STATUS(k2v_set_string(doc, "a", k2v_string_or(doc, "a", "?") + 1), K2V_OK);
    CHECK_STATUS(k2v_set_string(doc, "b", k2v_string_or(doc, "a", "?")), K2V_OK);
    CHECK(k2v_next(doc, &cursor, &entry));
    CHECK_STATUS(k2v_set_string(doc, entry.key, "three"), K2V_OK);
    CHECK_WRITTEN(doc, "a=\"three\"\nb=\"ne\"\n");
    cursor = (k2v_cursor)K2V_CURSOR_INIT;
    CHECK(k2v_next(doc, &cursor, &entry));
    CHECK_STATUS(k2v_remove(doc, entry.key, NULL), K2V_OK);
    CHECK_WRITTEN(doc, "b=\"ne\"\n");
    k2v_doc_free(doc);
}

/* ---- What cannot be read back is refused ---- */

static void test_refused(void)
{
    static const char file[] = "# c\na = \"1\"\n";
    static const char *const keys[] = { "",      "#a",  " a",  "a ", "a=b",    "a\"b", "a\nb",
                                        "a\\\nb", "a\\", "\t#a", "\t \t#a", "a\\ " };
    static const char *const texts[] = { "\"", "a\"b", "a\\", "\\\\\\", "a\nb", "\\\n" };
    static const char *const good_keys[] = { "a b",  "a\\=b", "a\\\"b", "a\\\\", "\ta", "a\t",
                                             "[x]",  "a#b",   "\t",     "a\rb",  ("\xEF\xBB\xBF" "k") };
    static const char *const empty_item[] = { "a", "" };
    static const char *const no_item[] = { "a", NULL };
    k2v_doc *doc = load_text(file);
    size_t i, removed = 42;

    for (i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        CONTEXT(keys[i]);
        CHECK_STATUS(k2v_set_string(doc, keys[i], "x"), K2V_ERR_BAD_KEY);
        CHECK_STATUS(k2v_set_strings(doc, keys[i], NULL, 0), K2V_ERR_BAD_KEY);
        CHECK_STATUS(k2v_remove(doc, keys[i], &removed), K2V_ERR_NO_KEY);
    }
    for (i = 0; i < sizeof texts / sizeof texts[0]; i++) {
        CONTEXT(texts[i]);
        CHECK_STATUS(k2v_set_string(doc, "a", texts[i]), K2V_ERR_BAD_TEXT);
        CHECK_STATUS(k2v_set_string(doc, "new", texts[i]), K2V_ERR_BAD_TEXT);
        CHECK_STATUS(k2v_set_strings(doc, "a", &texts[i], 1), K2V_ERR_BAD_TEXT);
    }
    CONTEXT("");
    CHECK_STATUS(k2v_set_strings(doc, "a", empty_item, 2), K2V_ERR_EMPTY_ITEM);
    CHECK_STATUS(k2v_set_strings(doc, "a", empty_item + 1, 1), K2V_ERR_EMPTY_ITEM);
    CHECK_STATUS(k2v_set_strings(doc, "a", no_item, 2), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_set_strings(doc, "a", NULL, 2), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_set_string(doc, "a", NULL), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_set_string(doc, NULL, "a"), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_set_string(NULL, "a", "a"), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_set_encoded(doc, "a", NULL), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_add_comment(doc, NULL), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_write(doc, NULL, NULL), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_remove(doc, NULL, NULL), K2V_ERR_ARGUMENT);
    CHECK_SIZE(removed, 42);
    CHECK_WRITTEN(doc, file);
    k2v_doc_free(doc);

    /* Unusual but fine, also as the only key of a file. */
    for (i = 0; i < sizeof good_keys / sizeof good_keys[0]; i++) {
        k2v_doc *again;
        char *text = NULL;

        CONTEXT(good_keys[i]);
        k2v_new(NULL, &doc);
        CHECK_STATUS(k2v_set_string(doc, good_keys[i], "x"), K2V_OK);
        CHECK_STATUS(k2v_write(doc, &text, NULL), K2V_OK);
        again = load_text(text);
        CHECK_TEXT(k2v_string_or(again, good_keys[i], "?"), "x");
        k2v_doc_free(again);
        k2v_free(text);
        k2v_doc_free(doc);
    }
    CONTEXT("");
}

static void test_remove_count(void)
{
    k2v_doc *doc = load_text("a=\"1\"\nb=\"2\"\na=\"3\"\na=\"4\"\n");
    size_t removed = 0;

    /* The repeated entry in second place must not come into force. */
    CHECK_STATUS(k2v_remove(doc, "a", &removed), K2V_OK);
    CHECK_SIZE(removed, 3);
    CHECK(!k2v_has(doc, "a"));
    CHECK_STATUS(k2v_remove(doc, "a", &removed), K2V_ERR_NO_KEY);
    CHECK_SIZE(removed, 3);
    CHECK_WRITTEN(doc, "b=\"2\"\n");
    k2v_doc_free(doc);
}

/* ---- Random changes against a simple list ---- */

enum { MODEL_KEYS = 60 };

typedef struct model_entry {
    bool present, is_array;
    size_t count;
    char items[4][12];
} model_entry;

/* Keys that share beginnings and differ in single bits. */
static void model_key(int number, char key[16])
{
    static const char *const stems[] = { "a", "ab", "abc", "b", "\x01", "\xFF", "a\\=", "k.x y" };

    snprintf(key, 16, "%s%.*s", stems[number % 8], number / 8, "~~~~~~~~");
}

static void random_raw(uint64_t *state, char *out, size_t least)
{
    static const char *const parts[] = { "a", "1", "\\\"", "\\\\", "\\n", " ", "#", "=", "[", "]",
                                         ",", "\t", "\xC3\xA9", "\r", "'" };
    size_t count = least + random_below(state, 4), i;

    out[0] = '\0';
    for (i = 0; i < count; i++)
        strcat(out, parts[random_below(state, sizeof parts / sizeof parts[0])]);
}

static void check_model(const k2v_doc *doc, const model_entry *model)
{
    size_t present = 0, j;
    int i;

    for (i = 0; i < MODEL_KEYS; i++) {
        const model_entry *m = &model[i];
        char key[16];

        model_key(i, key);
        CONTEXT(key);
        CHECK(k2v_has(doc, key) == m->present);
        if (!m->present)
            continue;
        present++;
        if (m->is_array) {
            size_t count = 99;

            CHECK_STATUS(k2v_get_count(doc, key, &count), K2V_OK);
            CHECK_SIZE(count, m->count);
            for (j = 0; j < m->count; j++) {
                const char *item = NULL;

                CHECK_STATUS(k2v_get_item(doc, key, j, &item, NULL), K2V_OK);
                CHECK_TEXT(item, m->items[j]);
            }
        } else {
            CHECK_TEXT(k2v_string_or(doc, key, NULL), m->items[0]);
        }
    }
    CONTEXT("");
    CHECK_SIZE(k2v_key_count(doc), present);
}

static void test_random_changes(void)
{
    uint64_t state = 20260101;
    int round, step;

    for (round = 0; round < 60; round++) {
        model_entry model[MODEL_KEYS];
        k2v_doc *doc, *again;
        char *text = NULL;
        size_t length = 0;

        memset(model, 0, sizeof model);
        k2v_new(NULL, &doc);
        for (step = 0; step < 250; step++) {
            int number = (int)random_below(&state, MODEL_KEYS);
            model_entry *m = &model[number];
            char key[16];
            size_t j;

            model_key(number, key);
            switch (random_below(&state, 8)) {
            case 0:
            case 1:
            case 2:
                m->present = true;
                m->is_array = false;
                random_raw(&state, m->items[0], 0);
                CHECK_STATUS(k2v_set_string(doc, key, m->items[0]), K2V_OK);
                break;
            case 3:
            case 4: {
                const char *items[4];

                m->present = true;
                m->is_array = true;
                m->count = random_below(&state, 5);
                for (j = 0; j < m->count; j++) {
                    random_raw(&state, m->items[j], 1);
                    items[j] = m->items[j];
                }
                CHECK_STATUS(k2v_set_strings(doc, key, items, m->count), K2V_OK);
                break;
            }
            case 5:
                CHECK_STATUS(k2v_add_comment(doc, "a=\"comment\"\n\nx"), K2V_OK);
                break;
            default:
                CHECK_STATUS(k2v_remove(doc, key, NULL), m->present ? K2V_OK : K2V_ERR_NO_KEY);
                m->present = false;
                break;
            }
        }
        check_model(doc, model);
        CHECK_STATUS(k2v_write(doc, &text, &length), K2V_OK);
        again = load_bytes(text, length);
        CHECK_SIZE(k2v_diagnostic_count(again), 0);
        check_model(again, model);
        check_written(again, text, length);
        k2v_doc_free(again);
        k2v_doc_free(doc);
        k2v_free(text);
    }
}

/* ---- Files ---- */

static void write_file(const char *path, const char *text)
{
    FILE *file = fopen(path, "wb");

    if (file == NULL || fputs(text, file) == EOF || fclose(file) != 0) {
        perror(path);
        exit(1);
    }
}

static void check_file(const char *path, const char *expected)
{
    char text[4096];
    FILE *file = fopen(path, "rb");
    size_t length = file == NULL ? 0 : fread(text, 1, sizeof text - 1, file);

    CHECK(file != NULL);
    if (file != NULL)
        fclose(file);
    text[length] = '\0';
    CHECK_TEXT(text, expected);
}

/* Only root can set this up: somebody changes a file of theirs that belongs to
 * a group they are not in. Their own group must not gain access by that. */
static void test_foreign_group(k2v_doc *doc)
{
    const uid_t user = 12345;
    struct stat info;
    int status = -1;
    pid_t child;

    if (geteuid() != 0 || mkdir("theirs", 0700) != 0)
        return;
    write_file("theirs/f", "a=\"1\"\n");
    if (chown("theirs", user, user) == 0 && chown("theirs/f", user, user + 1) == 0 &&
        chmod("theirs/f", 0664) == 0) {
        fflush(NULL);
        child = fork();
        if (child == 0) {
            if (chdir("theirs") != 0 || setgid(user) != 0 || setuid(user) != 0)
                _exit(2);
            _exit(k2v_save_file(doc, "f", NULL) == K2V_OK ? 0 : 1);
        }
        CHECK(child > 0 && waitpid(child, &status, 0) == child);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
        CHECK(stat("theirs/f", &info) == 0 && info.st_uid == user && info.st_gid == user);
        CHECK((info.st_mode & 07777) == 0644);
    }
    CHECK(unlink("theirs/f") == 0 && rmdir("theirs") == 0);
}

/* Files that are open already and may have no name any more. */
static void test_descriptors(k2v_doc *doc, const char *expected)
{
    char path[40], text[100];
    int ends[2], fd;
    ssize_t got;

    if (access("/dev/fd/0", F_OK) != 0)
        return;
    CHECK(pipe(ends) == 0);
    snprintf(path, sizeof path, "/dev/fd/%d", ends[1]);
    CHECK_STATUS(k2v_save_file(doc, path, NULL), K2V_OK);
    close(ends[1]);
    got = read(ends[0], text, sizeof text - 1);
    text[got < 0 ? 0 : got] = '\0';
    CHECK_TEXT(text, expected);
    close(ends[0]);

    write_file("gone", "a longer text than the one that is written over it");
    fd = open("gone", O_RDWR);
    CHECK(fd >= 0 && unlink("gone") == 0);
    snprintf(path, sizeof path, "/dev/fd/%d", fd);
    CHECK_STATUS(k2v_save_file(doc, path, NULL), K2V_OK);
    got = pread(fd, text, sizeof text - 1, 0);
    text[got < 0 ? 0 : got] = '\0';
    CHECK_TEXT(text, expected);
    close(fd);
}

static void test_files(void)
{
    char folder[] = "k2v-test-XXXXXX";
    k2v_doc *doc = NULL;
    k2v_error error;
    struct stat info;
    int system_error = 0, ends[2];

    if (mkdtemp(folder) == NULL || chdir(folder) != 0) {
        perror(folder);
        exit(1);
    }

    CHECK_STATUS(k2v_load_file("missing", NULL, &doc, &error), K2V_ERR_FILE_MISSING);
    CHECK(doc == NULL && error.system_error == ENOENT);
    CHECK_STATUS(k2v_load_file(".", NULL, &doc, &error), K2V_ERR_FILE_DIRECTORY);
    CHECK(error.system_error == EISDIR);
    CHECK_STATUS(k2v_load_file(NULL, NULL, &doc, &error), K2V_ERR_ARGUMENT);
    CHECK_STATUS(k2v_load_fd(-1, NULL, &doc, &error), K2V_ERR_FILE_READ);
    CHECK(error.system_error == EBADF);

    /* Permission bits stay, and nothing else is left in the directory. */
    write_file("f", "# c\na = \"1\"\n");
    CHECK(chmod("f", 0640) == 0);
    CHECK_STATUS(k2v_load_file("f", NULL, &doc, &error), K2V_OK);
    CHECK_STATUS(k2v_set_int64(doc, "a", 2), K2V_OK);
    CHECK_STATUS(k2v_save_file(doc, "f", NULL), K2V_OK);
    check_file("f", "# c\na = \"2\"\n");
    CHECK(stat("f", &info) == 0 && (info.st_mode & 07777) == 0640);

    /* Root can write to the files of others; they still own them afterwards. */
    if (geteuid() == 0 && chown("f", 1, 2) == 0) {
        CHECK(chmod("f", 04750) == 0);
        CHECK_STATUS(k2v_save_file(doc, "f", NULL), K2V_OK);
        CHECK(stat("f", &info) == 0 && info.st_uid == 1 && info.st_gid == 2);
        CHECK((info.st_mode & 07777) == 04750);
        CHECK(chown("f", 0, 0) == 0);
    }

    /* A symbolic link stays a link, also in a chain and across directories. */
    CHECK(mkdir("sub", 0755) == 0 && symlink("../f", "sub/link") == 0 &&
          symlink("sub/link", "chain") == 0);
    CHECK_STATUS(k2v_set_int64(doc, "a", 3), K2V_OK);
    CHECK_STATUS(k2v_save_file(doc, "chain", NULL), K2V_OK);
    check_file("f", "# c\na = \"3\"\n");
    CHECK(lstat("chain", &info) == 0 && S_ISLNK(info.st_mode));
    CHECK(lstat("sub/link", &info) == 0 && S_ISLNK(info.st_mode));

    /* A link to a file that does not exist yet creates that file. */
    CHECK(symlink("later", "dangling") == 0);
    CHECK_STATUS(k2v_save_file(doc, "dangling", NULL), K2V_OK);
    check_file("later", "# c\na = \"3\"\n");
    CHECK(symlink("loop", "loop") == 0);
    CHECK_STATUS(k2v_save_file(doc, "loop", &system_error), K2V_ERR_FILE_OPEN);
    CHECK(system_error == ELOOP);

    /* Refused targets keep their content. */
    CHECK(chmod("f", 0444) == 0);
    CHECK_STATUS(k2v_set_int64(doc, "a", 4), K2V_OK);
    CHECK_STATUS(k2v_save_file(doc, "f", &system_error), K2V_ERR_FILE_ACCESS);
    CHECK(system_error == EACCES);
    check_file("f", "# c\na = \"3\"\n");
    CHECK_STATUS(k2v_save_file(doc, "sub", &system_error), K2V_ERR_FILE_DIRECTORY);
    CHECK_STATUS(k2v_save_file(doc, "none/f", &system_error), K2V_ERR_FILE_MISSING);
    CHECK_STATUS(k2v_save_file(doc, "", &system_error), K2V_ERR_FILE_MISSING);
    CHECK_STATUS(k2v_save_file(doc, NULL, &system_error), K2V_ERR_ARGUMENT);
    CHECK(system_error == EINVAL);
    if (access("/dev/full", W_OK) == 0) {
        CHECK_STATUS(k2v_save_file(doc, "/dev/full", &system_error), K2V_ERR_FILE_WRITE);
        CHECK(system_error == ENOSPC);
    }

    /* A failure in the middle of writing: the old file stays complete, and the
     * rmdir() below finds out if the new one is left behind. */
    {
        struct rlimit limit, small;

        CHECK(chmod("f", 0600) == 0);
        CHECK(getrlimit(RLIMIT_FSIZE, &limit) == 0);
        small = limit;
        small.rlim_cur = 5;
        signal(SIGXFSZ, SIG_IGN);
        CHECK(setrlimit(RLIMIT_FSIZE, &small) == 0);
        CHECK_STATUS(k2v_save_file(doc, "f", &system_error), K2V_ERR_FILE_WRITE);
        CHECK(setrlimit(RLIMIT_FSIZE, &limit) == 0);
        CHECK(system_error == EFBIG);
        check_file("f", "# c\na = \"3\"\n");
    }

    test_foreign_group(doc);
    test_descriptors(doc, "# c\na = \"4\"\n");

    /* Pipes report no size and deliver their content in pieces. */
    CHECK(pipe(ends) == 0);
    CHECK(write(ends[1], "a=\"1\"\nb=", 8) == 8 && write(ends[1], "\"2\"", 3) == 3);
    close(ends[1]);
    k2v_doc_free(doc);
    CHECK_STATUS(k2v_load_fd(ends[0], NULL, &doc, &error), K2V_OK);
    close(ends[0]);
    CHECK_TEXT(k2v_string_or(doc, "b", "?"), "2");
    k2v_doc_free(doc);

    /* A limit is there for input without an end, so reading must stop at it. The
     * file has an end: a mistake must not take all memory of the machine. */
    CHECK_STATUS(k2v_load_file("f", &(k2v_options){ .max_size = 12 }, &doc, &error), K2V_OK);
    k2v_doc_free(doc);
    CHECK_STATUS(k2v_load_file("f", &(k2v_options){ .max_size = 11 }, &doc, &error),
                 K2V_ERR_SIZE);
    CHECK(doc == NULL && error.system_error == 0);
    ends[0] = open("f", O_RDWR);
    CHECK(ends[0] >= 0 && ftruncate(ends[0], 1000000) == 0);
    CHECK_STATUS(k2v_load_fd(ends[0], &(k2v_options){ .max_size = 100000 }, &doc, NULL),
                 K2V_ERR_SIZE);
    CHECK(lseek(ends[0], 0, SEEK_CUR) <= 100001);
    close(ends[0]);

    CHECK(unlink("f") == 0 && unlink("chain") == 0 && unlink("sub/link") == 0 &&
          rmdir("sub") == 0 && unlink("later") == 0 && unlink("dangling") == 0 &&
          unlink("loop") == 0);
    CHECK(chdir("..") == 0);
    CHECK(rmdir(folder) == 0); /* fails if a temporary file was left */
}

int main(void)
{
    test_edits();
    test_types();
    test_own_text();
    test_refused();
    test_remove_count();
    test_random_changes();
    test_files();
    return check_result();
}
