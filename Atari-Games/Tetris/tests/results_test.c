#include "check.h"
#include "results.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static char directory[256];
static char paths[4][512];

/* A path in the directory of this test; up to four can be in use at once. */
static const char *in(const char *name)
{
    static int next;
    char *path = paths[next++ % 4];
    snprintf(path, sizeof paths[0], "%s/%s", directory, name);
    return path;
}

static void write_file(const char *path, const char *text)
{
    FILE *file = fopen(path, "w");
    CHECK(file != NULL);
    if (file != NULL) {
        fputs(text, file);
        fclose(file);
    }
}

static const char *read_file(const char *path)
{
    static char text[65536];
    FILE *file = fopen(path, "r");
    if (file == NULL)
        return "(no file)";
    text[fread(text, 1, sizeof text - 1, file)] = '\0';
    fclose(file);
    return text;
}

static Results one(long long points, const char *date, const char *name)
{
    Results results;
    memset(&results, 0, sizeof results);
    results.own.count = 1;
    results.own.entries[0].points = points;
    results.own.entries[0].second = points / 100;
    results.own.entries[0].level = 1 + (long)(points / 1000);
    strcpy(results.own.entries[0].date, date);
    strcpy(results.own.entries[0].name, name);
    return results;
}

static char message[MESSAGE_BYTES];
static Damage damage;
static Results stored;
static int place;

static bool add(const char *path, long long points, const char *date, const char *name)
{
    const Results more = one(points, date, name);
    return results_add(path, &more, &stored, &place, &damage, message);
}

static void test_names(void)
{
    char name[NAME_BYTES];
    check_case("names");
    clean_name("mira", name);
    CHECK_TEXT(name, "mira");
    clean_name("  a b\t\n ", name);
    CHECK_TEXT(name, "a b");
    clean_name("\033[31mred\007\177", name);
    CHECK_TEXT(name, "[31mred");
    clean_name("", name);
    CHECK_TEXT(name, "anonymous");
    clean_name("\t\033\n", name);
    CHECK_TEXT(name, "anonymous");
    clean_name("J\xC3\xBCrgen \xE2\x82\xAC \xF0\x9F\x90\x8D", name);
    CHECK_TEXT(name, "J\xC3\xBCrgen \xE2\x82\xAC \xF0\x9F\x90\x8D");
    clean_name("x\xC2\x9Bz\xFF\xC3", name); /* a control character in UTF-8, bytes that are no UTF-8 */
    CHECK_TEXT(name, "xz");
    clean_name("\xC0\x80\xED\xA0\x80\xE2\x80\xAE" "a", name); /* overlong, half of a pair, change of direction */
    CHECK_TEXT(name, "a");
    clean_name("0123456789012345678901234567890123456789", name);
    CHECK_TEXT(name, "01234567890123456789012345678901");
    char wide[4 * 50 + 1] = "";
    for (int i = 0; i < 50; i++)
        strcat(wide, "\xF0\x9F\x90\x8D");
    clean_name(wide, name);
    CHECK_NUMBER(strlen(name), 4 * NAME_LENGTH);
}

static void test_order_of_results(void)
{
    check_case("ten best, equal ones by date");
    Section section;
    memset(&section, 0, sizeof section);
    Result result = one(500, "2026-05-01T00:00:00Z", "a").own.entries[0];
    CHECK_NUMBER(section_insert(&section, &result), 0);
    result = one(500, "2026-06-01T00:00:00Z", "b").own.entries[0];
    CHECK_NUMBER(section_insert(&section, &result), 1);
    result = one(500, "2026-04-01T00:00:00Z", "c").own.entries[0];
    CHECK_NUMBER(section_insert(&section, &result), 0);
    CHECK_NUMBER(section_insert(&section, &result), 0); /* the same once more changes nothing */
    CHECK_NUMBER(section.count, 3);
    for (int i = 0; i < 7; i++) {
        result = one(600 + i, "2026-04-01T00:00:00Z", "d").own.entries[0];
        CHECK_NUMBER(section_insert(&section, &result), 0);
    }
    CHECK_NUMBER(section.count, 10);
    result = one(500, "2026-06-02T00:00:00Z", "e").own.entries[0];
    CHECK_NUMBER(section_insert(&section, &result), -1);
    CHECK_TEXT(section.entries[9].name, "b");
    result = one(501, "2026-06-02T00:00:00Z", "f").own.entries[0];
    CHECK_NUMBER(section_insert(&section, &result), 7);
    CHECK_NUMBER(section.count, 10);
    CHECK_TEXT(section.entries[9].name, "a");
}

static void test_writing(void)
{
    check_case("directories are created and the file is read back");
    const char *path = in("new/deep/scores");
    Results empty;
    CHECK(results_read(path, &empty, &damage, message));
    CHECK_NUMBER(empty.own.count, 0);
    CHECK(add(path, 324, "2026-12-27T10:00:00Z", "mira"));
    CHECK_NUMBER(place, 0);
    CHECK(add(path, 1500, "2026-12-27T11:00:00Z", "J\xC3\xBCrgen M"));
    CHECK_NUMBER(place, 0);
    CHECK(add(path, 5, "2026-12-27T12:00:00Z", "anonymous"));
    CHECK_NUMBER(place, 2);
    CHECK_TEXT(read_file(path),
               "tetris results 1\n"
               "1500\t15\t2\t2026-12-27T11:00:00Z\tJ\xC3\xBCrgen M\n"
               "324\t3\t1\t2026-12-27T10:00:00Z\tmira\n"
               "5\t0\t1\t2026-12-27T12:00:00Z\tanonymous\n");
    Results again;
    CHECK(results_read(path, &again, &damage, message));
    CHECK_NUMBER(again.own.count, stored.own.count);
    for (int i = 0; i < again.own.count; i++) {
        CHECK_NUMBER(again.own.entries[i].points, stored.own.entries[i].points);
        CHECK_NUMBER(again.own.entries[i].second, stored.own.entries[i].second);
        CHECK_NUMBER(again.own.entries[i].level, stored.own.entries[i].level);
        CHECK_TEXT(again.own.entries[i].date, stored.own.entries[i].date);
        CHECK_TEXT(again.own.entries[i].name, stored.own.entries[i].name);
    }
    CHECK_NUMBER(damage.damaged_lines, 0);

    check_case("rights of the file stay");
    chmod(path, 0640);
    CHECK(add(path, 6, "2026-12-27T12:00:00Z", "a"));
    struct stat status;
    CHECK(stat(path, &status) == 0);
    CHECK_NUMBER(status.st_mode & 0777, 0640);
}

static void test_damaged(void)
{
    check_case("damaged lines are skipped, the others stay");
    const char *path = in("damaged");
    char text[8192] = "tetris results 1\n"
                      "900\t9\t1\t2026-12-27T10:00:00Z\tgood\n"
                      "9x0\t9\t1\t2026-12-27T10:00:00Z\tletters in the number\n"
                      "-5\t9\t1\t2026-12-27T10:00:00Z\tnegative\n"
                      "99999999999999999999999\t9\t1\t2026-12-27T10:00:00Z\ttoo large\n"
                      "800\t9\t1\t2026-12-2\n"
                      "800\n"
                      "\n"
                      "700\t9\t1\t2026-12-27T10:00:00Z\t\n";
    memset(text + strlen(text), 'x', 5000); /* a line that is too long */
    strcat(text, "\n600\t9\t1\t2026-12-27T10:00:00Z\tno end of line");
    write_file(path, text);
    Results results;
    CHECK(results_read(path, &results, &damage, message));
    CHECK_NUMBER(damage.damaged_lines, 6);
    CHECK_NUMBER(damage.first_damaged, 3);
    CHECK_NUMBER(results.own.count, 3);
    CHECK_TEXT(results.own.entries[1].name, "anonymous");
    CHECK_TEXT(results.own.entries[2].name, "no end of line");
    CHECK(add(path, 650, "2026-12-27T10:00:00Z", "new"));
    CHECK_NUMBER(place, 2);
    CHECK_NUMBER(stored.own.count, 4);

    check_case("a zero byte damages only its own line");
    path = in("zero");
    FILE *zero = fopen(path, "w");
    static const char with_zero[] = "tetris results 1\n"
                                    "900\t9\t1\t2026-12-27T10:00:00Z\tfirst\n"
                                    "8\0" "00\t9\t1\t2026-12-27T10:00:00Z\tzero\n"
                                    "700\t9\t1\t2026-12-27T10:00:00Z\tafter it\n";
    fwrite(with_zero, 1, sizeof with_zero - 1, zero);
    fclose(zero);
    CHECK(results_read(path, &results, &damage, message));
    CHECK_NUMBER(damage.damaged_lines, 1);
    CHECK_NUMBER(damage.first_damaged, 3);
    CHECK_NUMBER(results.own.count, 2);
    CHECK_TEXT(results.own.entries[1].name, "after it");

    check_case("a damaged heading does not change the kind of the results");
    path = in("heading");
    write_file(path, "tetris resu1ts 1\n"
                     "900\t9\t1\t2026-12-27T10:00:00Z\tann\n"
                     "four-columns\t212\t106\t2\tmira\n");
    CHECK(add(path, 950, "2026-12-27T10:00:00Z", "new"));
    CHECK_NUMBER(damage.damaged_lines, 1);
    CHECK_TEXT(read_file(path), "tetris results 1\n"
                                "950\t9\t1\t2026-12-27T10:00:00Z\tnew\n"
                                "900\t9\t1\t2026-12-27T10:00:00Z\tann\n"
                                "four-columns\t212\t106\t2\tmira\n");

    check_case("dates that do not exist");
    static const char *const dates[] = {"2026-13-01T00:00:00Z", "2026-00-01T00:00:00Z", "2026-01-32T00:00:00Z",
                                        "2026-01-00T00:00:00Z", "2026-01-01T24:00:00Z", "2026-01-01T00:60:00Z",
                                        "2026-01-01T00:00:61Z"};
    for (size_t i = 0; i < sizeof dates / sizeof dates[0]; i++) {
        snprintf(text, sizeof text, "tetris results 1\n900\t9\t1\t%s\tann\n", dates[i]);
        write_file(in("dates"), text);
        CHECK(results_read(in("dates"), &results, &damage, message));
        CHECK_NUMBER(damage.damaged_lines, 1);
    }

    check_case("a file that is something else is left alone");
    path = in("letter");
    write_file(path, "Dear reader,\nthis is not a list.\n");
    CHECK(!add(path, 650, "2026-12-27T10:00:00Z", "new"));
    CHECK_CONTAINS(message, "is not a list of results");
    CHECK_TEXT(read_file(path), "Dear reader,\nthis is not a list.\n");
    CHECK_NUMBER(stored.own.count, 1); /* the result can still be shown */

    check_case("a huge file");
    path = in("huge");
    FILE *file = fopen(path, "w");
    for (int i = 0; i < 60000; i++)
        fputs("1\t1\t1\t2026-12-27T10:00:00Z\tx\n", file);
    fclose(file);
    CHECK(!results_read(path, &results, &damage, message));
    CHECK_CONTAINS(message, "too large");

    check_case("an empty file");
    path = in("empty");
    write_file(path, "");
    CHECK(results_read(path, &results, &damage, message));
    CHECK(add(path, 1, "2026-12-27T10:00:00Z", "new"));
}

static void test_four_columns(void)
{
    check_case("a list with four columns");
    static const char lines[] = "    212\t   106\t    2\tmira\n"
                                "     95\t    95\t    1\tanonymous\n"
                                "     90      45      2  Anna Maria\n";
    const char *path = in("four");
    write_file(path, lines);
    Results results;
    CHECK(results_read(path, &results, &damage, message));
    CHECK_NUMBER(damage.damaged_lines, 0);
    CHECK_NUMBER(results.own.count, 0);
    CHECK_NUMBER(results.four_columns.count, 3);
    CHECK_NUMBER(results.four_columns.entries[0].points, 212);
    CHECK_NUMBER(results.four_columns.entries[0].second, 106);
    CHECK_NUMBER(results.four_columns.entries[0].level, 2);
    CHECK_TEXT(results.four_columns.entries[0].name, "mira");
    CHECK_TEXT(results.four_columns.entries[2].name, "Anna Maria");

    check_case("a new result does not mix with the four columns and does not remove them");
    CHECK(add(path, 100, "2026-12-27T10:00:00Z", "new"));
    CHECK_NUMBER(place, 0);
    CHECK_TEXT(read_file(path),
               "tetris results 1\n"
               "100\t1\t1\t2026-12-27T10:00:00Z\tnew\n"
               "four-columns\t212\t106\t2\tmira\n"
               "four-columns\t95\t95\t1\tanonymous\n"
               "four-columns\t90\t45\t2\tAnna Maria\n");

    check_case("taking over twice changes nothing");
    const char *other = in("other");
    CHECK(add(other, 7, "2026-12-27T10:00:00Z", "x"));
    CHECK(results_add(other, &results, &stored, &place, &damage, message));
    CHECK(results_add(other, &results, &stored, &place, &damage, message));
    CHECK_NUMBER(stored.four_columns.count, 3);
    CHECK_NUMBER(stored.own.count, 1);
}

static void test_equal_results(void)
{
    check_case("two equal results without a date are two games");
    write_file(in("equal"), "95 95 1 bob\n95 95 1 bob\n80 80 1 ann\n");
    Results results;
    CHECK(results_read(in("equal"), &results, &damage, message));
    CHECK_NUMBER(results.four_columns.count, 3);
    write_file(in("target"), "95 95 1 bob\n");
    for (int i = 0; i < 2; i++) {
        CHECK(results_add(in("target"), &results, &stored, &place, &damage, message));
        CHECK_TEXT(read_file(in("target")), "tetris results 1\n"
                                            "four-columns\t95\t95\t1\tbob\n"
                                            "four-columns\t95\t95\t1\tbob\n"
                                            "four-columns\t80\t80\t1\tann\n");
    }
}

/* A group that is not the one new files get, or -1. */
static gid_t other_group(void)
{
    gid_t groups[64];
    if (geteuid() == 0)
        return getegid() + 1;
    const int count = getgroups(64, groups);
    for (int i = 0; i < count; i++)
        if (groups[i] != getegid())
            return groups[i];
    return (gid_t)-1;
}

static void test_group(void)
{
    check_case("a common list for a group");
    const gid_t group = other_group();
    if (group == (gid_t)-1) {
        printf("skipped: a common list for a group (this user is in one group only)\n");
        return;
    }
    CHECK(mkdir(in("group"), 0770) == 0);
    CHECK(chown(in("group"), (uid_t)-1, group) == 0);
    chmod(in("group"), 0770);
    const mode_t mask = umask(077);
    CHECK(add(in("group/scores"), 1, "2026-12-27T10:00:00Z", "a"));
    umask(mask);
    struct stat status;
    CHECK(stat(in("group/scores"), &status) == 0);
    CHECK_NUMBER(status.st_gid, group);
    CHECK_NUMBER(status.st_mode & 0777, 0640);
    CHECK(stat(in("group/scores.lock"), &status) == 0);
    CHECK_NUMBER(status.st_gid, group);
    CHECK_NUMBER(status.st_mode & 0777, 0660);
}

/* Adds a result as another user; needs root. */
static bool add_as(uid_t user, const char *folder, long long points, const char *expected)
{
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
        /* A relative name, because the user may not be allowed to pass the directories above. */
        if (chdir(folder) != 0 || setgid(user) != 0 || setuid(user) != 0)
            _exit(3);
        const bool good = add("scores", points, "2026-12-27T10:00:00Z", "a");
        _exit(expected == NULL ? !good : good || strstr(message, expected) == NULL);
    }
    int status = -1;
    waitpid(child, &status, 0);
    return status == 0;
}

static void test_two_users(void)
{
    check_case("two users with a common list");
    if (geteuid() != 0) {
        printf("skipped: two users with a common list (only possible as root)\n");
        return;
    }
    mkdir(in("everybody"), 0777);
    chmod(in("everybody"), 0777);
    CHECK(add_as(2001, in("everybody"), 10, NULL));
    CHECK(add_as(2002, in("everybody"), 20, NULL));
    CHECK(add_as(2001, in("everybody"), 30, NULL));
    CHECK_TEXT(read_file(in("everybody/scores")), "tetris results 1\n"
                                                  "30\t0\t1\t2026-12-27T10:00:00Z\ta\n"
                                                  "20\t0\t1\t2026-12-27T10:00:00Z\ta\n"
                                                  "10\t0\t1\t2026-12-27T10:00:00Z\ta\n");
    mkdir(in("sticky"), 0777);
    chmod(in("sticky"), 01777);
    CHECK(add_as(2001, in("sticky"), 10, NULL));
    CHECK(add_as(2002, in("sticky"), 20, "sticky bit"));
    CHECK_TEXT(read_file(in("sticky/scores")), "tetris results 1\n10\t0\t1\t2026-12-27T10:00:00Z\ta\n");
}

static void test_wrong_places(void)
{
    check_case("places that cannot hold a list");
    CHECK(!add("/dev/full", 1, "2026-12-27T10:00:00Z", "a"));
    CHECK(message[0] != '\0');
    mkdir(in("folder"), 0700);
    CHECK(!add(in("folder"), 1, "2026-12-27T10:00:00Z", "a"));
    CHECK_CONTAINS(message, "not a regular file");
    CHECK(mkfifo(in("pipe"), 0600) == 0);
    CHECK(!add(in("pipe"), 1, "2026-12-27T10:00:00Z", "a")); /* must not wait for a reader */
    CHECK_CONTAINS(message, "not a regular file");
    write_file(in("file"), "x");
    CHECK(!add(in("file/scores"), 1, "2026-12-27T10:00:00Z", "a"));
    char endless[6000];
    memset(endless, 'a', sizeof endless - 1);
    endless[0] = '/';
    endless[sizeof endless - 1] = '\0';
    CHECK(!add(endless, 1, "2026-12-27T10:00:00Z", "a"));
    CHECK_CONTAINS(message, "too long");
    CHECK(!add("/proc/tetris/scores", 1, "2026-12-27T10:00:00Z", "a"));
    CHECK_NUMBER(stored.own.count, 1);

    check_case("read-only directory");
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
        mkdir(in("fixed"), 0755);
        const bool prepared = add(in("fixed/scores"), 55, "2026-12-27T10:00:00Z", "a");
        chmod(in("fixed"), 0555);
        /* Root may write everywhere, so it goes on as nobody, with a relative name because nobody may not
         * be allowed to pass the directories above. */
        if (chdir(in("fixed")) != 0 || (geteuid() == 0 && (setgid(65534) != 0 || setuid(65534) != 0)))
            _exit(3);
        const bool written = add("scores", 66, "2026-12-27T10:00:00Z", "b");
        /* The list can still be shown, with the new result in it. */
        _exit(prepared && !written && stored.own.count == 2 && place == 0 && strstr(message, "cannot") ? 0 : 4);
    }
    int status = -1;
    waitpid(child, &status, 0);
    CHECK_NUMBER(status, 0);
    chmod(in("fixed"), 0755);
    CHECK_TEXT(strstr(read_file(in("fixed/scores")), "\n") + 1, "55\t0\t1\t2026-12-27T10:00:00Z\ta\n");
}

static void test_no_space(void)
{
    check_case("a full disk leaves the list as it was");
    const char *path = in("full/scores");
    CHECK(add(path, 10, "2026-12-27T10:00:00Z", "first"));
    char before[4096];
    strcpy(before, read_file(path));
    fflush(stdout);
    const pid_t child = fork();
    if (child == 0) {
        const struct rlimit limit = {20, 20}; /* writing more than 20 bytes fails */
        signal(SIGXFSZ, SIG_IGN);
        setrlimit(RLIMIT_FSIZE, &limit);
        const bool written = add(path, 20, "2026-12-27T10:00:00Z", "second");
        _exit(!written && strstr(message, "cannot write") != NULL ? 0 : 4);
    }
    int status = -1;
    waitpid(child, &status, 0);
    CHECK_NUMBER(status, 0);
    CHECK_TEXT(read_file(path), before);
    char command[600];
    snprintf(command, sizeof command, "test \"$(ls -A '%s')\" = 'scores\nscores.lock'", in("full"));
    CHECK_NUMBER(system(command), 0); /* no half-written file stays behind */
}

static void test_links(void)
{
    check_case("a link in a directory for everybody is a trap");
    write_file(in("treasure"), "tetris results 1\n");
    mkdir(in("shared"), 0777);
    chmod(in("shared"), 01777);
    CHECK(symlink(in("treasure"), in("shared/scores")) == 0);
    CHECK(!add(in("shared/scores"), 1, "2026-12-27T10:00:00Z", "a"));
    CHECK_CONTAINS(message, "not followed");
    CHECK_TEXT(read_file(in("treasure")), "tetris results 1\n");
    Results results;
    CHECK(!results_read(in("shared/scores"), &results, &damage, message));

    unlink(in("shared/scores"));
    CHECK(symlink(in("treasure"), in("shared/scores.lock")) == 0);
    CHECK(!add(in("shared/scores"), 1, "2026-12-27T10:00:00Z", "a"));
    CHECK_TEXT(read_file(in("treasure")), "tetris results 1\n");
    unlink(in("shared/scores.lock"));

    chmod(in("treasure"), 0600);
    CHECK(link(in("treasure"), in("shared/scores.lock")) == 0); /* a second name of a private file */
    CHECK(!add(in("shared/scores"), 1, "2026-12-27T10:00:00Z", "a"));
    CHECK_CONTAINS(message, "scores.lock is not a file of this program");
    struct stat status;
    CHECK(stat(in("treasure"), &status) == 0);
    CHECK_NUMBER(status.st_mode & 0777, 0600); /* not opened for everybody */
    unlink(in("shared/scores.lock"));

    check_case("the same for a directory on the way");
    mkdir(in("vault"), 0700);
    CHECK(symlink(in("vault"), in("shared/games")) == 0);
    CHECK(!add(in("shared/games/scores"), 1, "2026-12-27T10:00:00Z", "a"));
    CHECK_CONTAINS(message, "shared/games is a link");
    CHECK(!add(in("shared//games/deeper/scores"), 1, "2026-12-27T10:00:00Z", "a"));
    CHECK_CONTAINS(message, "not followed");
    CHECK(rmdir(in("vault")) == 0); /* still empty */
    CHECK(!results_read(in("shared/games/scores"), &results, &damage, message));

    check_case("a common list can be used by everybody");
    const mode_t mask = umask(077);
    CHECK(add(in("shared/scores"), 1, "2026-12-27T10:00:00Z", "a"));
    umask(mask);
    CHECK(stat(in("shared/scores"), &status) == 0 && (status.st_mode & 0444) == 0444);
    CHECK(stat(in("shared/scores.lock"), &status) == 0 && (status.st_mode & 0666) == 0666);

    check_case("a link in a private directory is followed");
    mkdir(in("private"), 0700);
    mkdir(in("elsewhere"), 0700);
    write_file(in("elsewhere/list"), "");
    CHECK(symlink("../elsewhere/list", in("private/scores")) == 0);
    CHECK(add(in("private/scores"), 77, "2026-12-27T10:00:00Z", "a"));
    CHECK(lstat(in("private/scores"), &status) == 0 && S_ISLNK(status.st_mode));
    CHECK_CONTAINS(read_file(in("elsewhere/list")), "77\t");
    CHECK(symlink("nowhere", in("private/broken")) == 0);
    CHECK(!add(in("private/broken"), 77, "2026-12-27T10:00:00Z", "a"));
    CHECK(symlink("../elsewhere", in("private/folder")) == 0);
    CHECK(add(in("private/folder/second"), 78, "2026-12-27T10:00:00Z", "a"));
    CHECK_CONTAINS(read_file(in("elsewhere/second")), "78\t");
}

static void test_many_writers(void)
{
    check_case("20 writers at the same time");
    const char *path = in("crowd/scores");
    fflush(stdout);
    for (int i = 0; i < 20; i++) {
        if (fork() == 0) {
            char name[16];
            snprintf(name, sizeof name, "player %d", i);
            const bool good = add(path, 100 * (i + 1), "2026-12-27T10:00:00Z", name);
            if (!good)
                fprintf(stderr, "%s\n", message);
            _exit(good ? 0 : 1);
        }
    }
    for (int i = 0; i < 20; i++) {
        int status = -1;
        wait(&status);
        CHECK_NUMBER(status, 0);
    }
    Results results;
    CHECK(results_read(path, &results, &damage, message));
    CHECK_NUMBER(damage.damaged_lines, 0);
    CHECK_NUMBER(results.own.count, 10);
    for (int i = 0; i < results.own.count; i++)
        CHECK_NUMBER(results.own.entries[i].points, 2000 - 100 * i);
}

static void test_usual_path(void)
{
    char path[512];
    check_case("the usual place");
    setenv("XDG_DATA_HOME", "/data", 1);
    setenv("HOME", "/home/mira", 1);
    CHECK(results_usual_path(path, sizeof path));
    CHECK_TEXT(path, "/data/tetris/scores");
    setenv("XDG_DATA_HOME", "relative", 1); /* not valid, so it counts as missing */
    CHECK(results_usual_path(path, sizeof path));
    CHECK_TEXT(path, "/home/mira/.local/share/tetris/scores");
    unsetenv("XDG_DATA_HOME");
    CHECK(results_usual_path(path, sizeof path));
    CHECK_TEXT(path, "/home/mira/.local/share/tetris/scores");
    CHECK(!results_usual_path(path, 10));
}

static void test_printing(void)
{
    check_case("printing");
    Results results = one(1500, "2026-12-27T11:00:00Z", "J\xC3\xBCrgen");
    Result four = {212, 106, 2, "", "mira"};
    Result second = one(324, "2026-12-26T11:00:00Z", "mira").own.entries[0];
    section_insert(&results.own, &second);
    section_insert(&results.four_columns, &four);
    char text[2048];
    FILE *file = tmpfile();
    results_print(file, &results, 1);
    rewind(file);
    text[fread(text, 1, sizeof text - 1, file)] = '\0';
    fclose(file);
    CHECK_TEXT(text,
               "  Rank      Points   Rows  Level  Date        Name\n"
               "     1        1500     15      2  2026-12-27  J\xC3\xBCrgen\n"
               ">    2         324      3      1  2026-12-26  mira    <- new\n"
               "\n"
               "Results from a list with four columns, which are counted in another way:\n"
               "  Rank      Result      Points  Level  Name\n"
               "     1         212         106      2  mira\n");
}

int main(void)
{
    const char *base = getenv("TMPDIR");
    snprintf(directory, sizeof directory, "%s/tetris-test-XXXXXX", base != NULL && *base != '\0' ? base : "/tmp");
    if (mkdtemp(directory) == NULL) {
        perror(directory);
        return 1;
    }
    test_names();
    test_order_of_results();
    test_writing();
    test_damaged();
    test_four_columns();
    test_equal_results();
    test_group();
    test_two_users();
    test_wrong_places();
    test_no_space();
    test_links();
    test_many_writers();
    test_usual_path();
    test_printing();
    char command[600];
    snprintf(command, sizeof command, "rm -rf '%s'", directory);
    CHECK_NUMBER(system(command), 0);
    return check_finish();
}
