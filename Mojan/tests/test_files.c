/* Reading and saving real files, also when system calls fail, and with too little memory. */
#include "support.h"

#include "mem.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/xattr.h>
#endif

static char dir[600]; /* a new directory for every run; the program works inside of it */

/* ---- helpers --------------------------------------------------------------------------------- */

static void put_file(const char *name, const char *s, size_t n)
{
    int fd = open(name, O_WRONLY | O_CREAT | O_TRUNC, 0644);

    CHECK(fd >= 0 && write(fd, s, n) == (ssize_t)n);
    close(fd);
}
#define PUT(name, text) put_file(name, text, sizeof(text) - 1)

static char content[1 << 20];

static size_t get_file(const char *name)
{
    int fd = open(name, O_RDONLY);
    ssize_t n = fd < 0 ? -1 : read(fd, content, sizeof content);

    if (fd >= 0)
        close(fd);
    return n < 0 ? 0 : (size_t)n;
}

static void check_file(const char *file, int line, const char *name, const char *s, size_t n)
{
    size_t got = get_file(name);

    if (access(name, F_OK) != 0)
        fail(file, line, name);
    check_bytes(file, line, name, content, got, s, n);
}
#define FILE_IS(name, text) check_file(__FILE__, __LINE__, name, text, sizeof(text) - 1)

/* Files in the directory whose names contain `part`; removes them if `clean` is set. */
static int find_files(const char *part, bool clean)
{
    DIR *d = opendir(".");
    struct dirent *entry;
    int n = 0;

    while (d && (entry = readdir(d)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 ||
            !strstr(entry->d_name, part))
            continue;
        n++;
        if (clean)
            CHECK(unlink(entry->d_name) == 0);
    }
    if (d)
        closedir(d);
    return n;
}

static struct editor *open_file(const char *name)
{
    struct editor *e = start_editor("", 0, NULL);
    char reason[REASON_SIZE];

    CHECK(editor_open(e, name, reason));
    return e;
}

static mode_t mode_of(const char *name)
{
    struct stat st;

    return stat(name, &st) == 0 ? st.st_mode & 07777 : 0;
}

/* ---- ordinary use ---------------------------------------------------------------------------- */

#define ROUND_TRIP(before, after)                                                                  \
    do {                                                                                           \
        struct editor *e;                                                                          \
        PUT("trip", before);                                                                       \
        e = open_file("trip");                                                                     \
        press_keys(e, "<C-s>");                                                                    \
        FILE_IS("trip", before);                                                                   \
        press_keys(e, "x<C-s>");                                                                   \
        FILE_IS("trip", after);                                                                    \
        CHECK(!doc_changed(&e->doc));                                                              \
        press_keys(e, "<C-z><C-s>");                                                               \
        FILE_IS("trip", before);                                                                   \
        stop_editor(e);                                                                            \
    } while (0)

static void test_round_trip(void)
{
    ROUND_TRIP("a\r\nb\r\n", "xa\r\nb\r\n");
    ROUND_TRIP("a\nb", "xa\nb");
    ROUND_TRIP("a\r\nb\nc\n", "xa\r\nb\nc\n");
    ROUND_TRIP("", "x\n");
    ROUND_TRIP("\xff\0z\n", "x\xff\0z\n");
    ROUND_TRIP("\n\n", "x\n\n");
    ROUND_TRIP("\xef\xbb\xbf\r", "\xef\xbb\xbfx\r");
}

static void test_messages(void)
{
    struct editor *e;

    PUT("m", "a\nb");
    e = open_file("m");
    press_keys(e, "<C-s>");
    CHECK_STRING(e->message, "Saved m: 2 lines, 3 bytes");
    press_keys(e, "x<C-q>s");
    CHECK(e->finished);
    stop_editor(e);

    e = open_file("new");
    CHECK_STRING(e->message, "New file. Ctrl+S saves it, F1 shows all keys");
    CHECK(!doc_changed(&e->doc));
    press_keys(e, "a<C-s>");
    CHECK_STRING(e->message, "Saved new: 1 line, 2 bytes");
    FILE_IS("new", "a\n");
    CHECK_NUMBER(mode_of("new"), 0666 & ~022);
    stop_editor(e);

    /* A name and the language that belongs to it. */
    e = start_editor("", 0, NULL);
    press_keys(e, "int<C-s>x.c<Enter>");
    FILE_IS("x.c", "int\n");
    CHECK(e->doc.colours.syntax.lang == language_by_name("c"));
    CHECK_STRING(row_of(screen_colours(e), 0), "ttt"
                 ".............................................................................");
    /* Save as offers the name for editing. */
    press_keys(e, "<C-o><Backspace>h<Enter>");
    FILE_IS("x.h", "int\n");
    CHECK_STRING(e->name, "x.h");
    press_keys(e, "<F12><C-c><C-o>~<Esc>");
    CHECK_STRING(e->name, "x.h");
    stop_editor(e);
}

static void test_home(void)
{
    struct editor *e = start_editor("a\n", 2, NULL);

    setenv("HOME", dir, 1);
    press_keys(e, "<C-s>~/in_home<Enter>");
    FILE_IS("in_home", "a\n");
    stop_editor(e);
    e = start_editor("a\n", 2, NULL);
    press_keys(e, "<C-s>~x<Enter>");
    FILE_IS("~x", "a\n");
    stop_editor(e);
}

static void test_existing_target(void)
{
    struct editor *e = start_editor("mine\n", 5, NULL);

    PUT("theirs", "theirs\n");
    press_keys(e, "<C-s>theirs<Enter>");
    FILE_IS("theirs", "theirs\n");
    CHECK_STRING(row_of(screen_text(e), 23), "File exists. Replace it?  y yes, n no   (theirs)");
    press_keys(e, "<F5>x<Enter>n");
    FILE_IS("theirs", "theirs\n");
    CHECK(e->name == NULL);
    CHECK_NUMBER(e->question, ASK_NOTHING);
    press_keys(e, "<C-s>theirs<Enter>");
    /* If it changes once more before the answer, the question comes again. */
    PUT("theirs", "other\n");
    press_keys(e, "y");
    FILE_IS("theirs", "other\n");
    CHECK_NUMBER(e->question, ASK_OVERWRITE);
    press_keys(e, "y");
    FILE_IS("theirs", "mine\n");
    CHECK_STRING(e->name, "theirs");
    press_keys(e, "x<C-s>");
    FILE_IS("theirs", "xmine\n");
    /* Another name for the own file needs no question. */
    press_keys(e, "<C-o><Home>./<Enter>");
    CHECK_STRING(e->name, "./theirs");
    CHECK_NUMBER(e->question, ASK_NOTHING);
    stop_editor(e);

    /* A file with the name of a new document that appeared in the meantime. */
    e = open_file("late");
    press_keys(e, "a");
    PUT("late", "late\n");
    press_keys(e, "<C-s>");
    FILE_IS("late", "late\n");
    CHECK_NUMBER(e->question, ASK_CHANGED);
    press_keys(e, "o");
    FILE_IS("late", "a\n");
    stop_editor(e);
}

static void test_changed_by_others(void)
{
    struct editor *e;
    struct timespec times[2] = {{1000, 0}, {1000, 0}};

    PUT("shared", "one\n");
    e = open_file("shared");
    PUT("shared", "two\n");
    press_keys(e, "x<C-s>");
    FILE_IS("shared", "two\n");
    CHECK_STRING(row_of(screen_text(e), 23),
                 "Changed by another program:  o overwrite, a save as, Esc cancel");
    press_keys(e, "<Esc>");
    CHECK(doc_changed(&e->doc));
    press_keys(e, "<C-s>a<Backspace>2<Enter>");
    FILE_IS("share2", "xone\n");
    stop_editor(e);

    PUT("shared", "one\n");
    e = open_file("shared");
    PUT("shared", "two\n");
    press_keys(e, "x<C-q>s");
    CHECK(!e->finished);
    press_keys(e, "o");
    CHECK(e->finished);
    FILE_IS("shared", "xone\n");
    stop_editor(e);

    /* Only touched: nothing is lost, so there is no question. */
    e = open_file("shared");
    CHECK(utimensat(AT_FDCWD, "shared", times, 0) == 0);
    press_keys(e, "y<C-s>");
    CHECK_NUMBER(e->question, ASK_NOTHING);
    FILE_IS("shared", "yxone\n");
    /* Deleted: it is written again. */
    unlink("shared");
    press_keys(e, "z<C-s>");
    FILE_IS("shared", "yzxone\n");
    stop_editor(e);
}

static void test_links(void)
{
    struct editor *e;
    struct stat a, b;
    char target[100] = "";

    CHECK(mkdir("deep", 0755) == 0);
    PUT("deep/real", "a\n");
    CHECK(chmod("deep/real", 0751) == 0);
    CHECK(symlink("deep/real", "link") == 0 && symlink("link", "link2") == 0);
    e = open_file("link2");
    press_keys(e, "x<C-s>");
    FILE_IS("deep/real", "xa\n");
    CHECK_NUMBER(mode_of("deep/real"), 0751);
    CHECK(readlink("link2", target, sizeof target) == 4 && readlink("link", target, 99) == 9);
    stop_editor(e);

    /* A link to a file that does not exist yet. */
    CHECK(symlink("deep/later", "dangling") == 0);
    e = open_file("dangling");
    press_keys(e, "x<C-s>");
    FILE_IS("deep/later", "x\n");
    CHECK(lstat("dangling", &a) == 0 && S_ISLNK(a.st_mode));
    stop_editor(e);

    CHECK(symlink("loop", "loop") == 0);
    e = start_editor("a\n", 2, NULL);
    press_keys(e, "<C-s>loop<Enter>");
    CHECK_STRING(e->message, "Not saved: loop: Too many levels of symbolic links");
    stop_editor(e);

    /* Hard links stay together. */
    PUT("hard1", "long text\n");
    CHECK(link("hard1", "hard2") == 0);
    e = open_file("hard1");
    press_keys(e, "<S-End><Delete>new<C-s>");
    FILE_IS("hard2", "new\n");
    press_keys(e, "<End> and longer than before<C-s>");
    FILE_IS("hard2", "new and longer than before\n");
    CHECK(stat("hard1", &a) == 0 && stat("hard2", &b) == 0 && a.st_ino == b.st_ino);
    CHECK_NUMBER(e->question, ASK_NOTHING);
    press_keys(e, "<C-s>");
    CHECK_NUMBER(e->question, ASK_NOTHING);
    stop_editor(e);
    CHECK_NUMBER(find_files("save", false), 0);
}

static void test_refused(void)
{
    static const struct {
        const char *name, *reason;
    } cases[] = {
        {"folder", "folder: is a directory"},
        {"pipe", "pipe: is a pipe, not a text file"},
        {"/dev/null", "/dev/null: is a device, not a text file"},
        {"plain/x", "plain/x: Not a directory"},
    };
    struct editor *e;
    char reason[REASON_SIZE];
    size_t i;

    CHECK(mkdir("folder", 0755) == 0 && mkfifo("pipe", 0644) == 0);
    PUT("plain", "");
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        e = start_editor("", 0, NULL);
        CHECK(!editor_open(e, cases[i].name, reason));
        CHECK_STRING(reason, cases[i].reason);
        stop_editor(e);
    }
    e = start_editor("a\n", 2, NULL);
    press_keys(e, "<C-s>folder<Enter>");
    CHECK_STRING(e->message, "Not saved: folder: is a directory");
    CHECK(e->name == NULL);
    press_keys(e, "<C-s>none/x<Enter>");
    CHECK_STRING(e->message, "Not saved: none/x: No such file or directory");
    press_keys(e, "<C-s><C-k><C-Space><Enter>");
    CHECK_STRING(e->message, "Not saved: a name cannot contain ^@");
    CHECK(doc_changed(&e->doc) || e->doc.history.done == 0);
    stop_editor(e);
}

/* ---- rescue ---------------------------------------------------------------------------------- */

/* The message after opening a file. */
static const char *said_about(const char *file)
{
    static char message[sizeof((struct editor *)0)->message];
    struct editor *e = open_file(file);

    strcpy(message, e->message);
    stop_editor(e);
    return message;
}

static void test_rescue(void)
{
    static const struct timespec early[2] = {{1000, 0}, {1000, 0}};
    struct editor *e;
    struct content c;
    const char *name;
    struct stat st;
    char target[100];

    CHECK(mkdir("r", 0755) == 0);
    PUT("r/text", "abc\r\nd");
    e = open_file("r/text");
    press_keys(e, "x");
    c = editor_content(e);
    name = file_rescue(e->name, &c);
    CHECK(name && strcmp(name, "r/text.save") == 0);
    FILE_IS("r/text.save", "xabc\r\nd");
    CHECK_NUMBER(mode_of("r/text.save"), 0600);
    name = file_rescue(e->name, &c);
    CHECK(name && strcmp(name, "r/text.save.1") == 0);
    PUT("r/text.save.2", "");
    stop_editor(e);

    /* The newest one counts, whatever its number is. */
    CHECK(utimensat(AT_FDCWD, "r/text.save", early, 0) == 0);
    CHECK(utimensat(AT_FDCWD, "r/text.save.2", early, 0) == 0);
    CHECK_STRING(said_about("r/text"), "Text from an interrupted session is in r/text.save.1");
    CHECK(unlink("r/text.save") == 0);
    CHECK_STRING(said_about("r/text"), "Text from an interrupted session is in r/text.save.1");
    CHECK(rename("r/text.save.1", "r/text.save") == 0);
    CHECK_STRING(said_about("r/text"), "Text from an interrupted session is in r/text.save");

    e = start_editor("n\n", 2, NULL);
    c = editor_content(e);
    CHECK(chdir("r") == 0);
    /* A link that somebody has put there is not followed. */
    CHECK(symlink("victim", "mojan.save") == 0);
    name = file_rescue(NULL, &c);
    CHECK(name && strcmp(name, "mojan.save.1") == 0);
    CHECK(stat("victim", &st) != 0);
    CHECK(readlink("mojan.save", target, sizeof target) == 6);
    CHECK(chdir("..") == 0);

    /* The directory is gone: the home directory takes the text. */
    file_rescue_prepare();
    name = file_rescue("gone/away.txt", &c);
    CHECK(name && strstr(name, "/away.txt.save") != NULL);
    FILE_IS("away.txt.save", "n\n");
    CHECK(file_find_rescued("gone/away.txt") != NULL);
    stop_editor(e);
}

/* ---- rights ---------------------------------------------------------------------------------- */

static void check_rights(void)
{
    struct editor *e;
    char reason[REASON_SIZE];
    struct stat st;

    e = start_editor("", 0, NULL);
    CHECK(!editor_open(e, "secret", reason));
    CHECK_STRING(reason, "secret: Permission denied");
    stop_editor(e);

    e = open_file("protected");
    CHECK_STRING(row_of(screen_text(e), 22), "protected  read-only"
                 "                                               Line 1, Col 1");
    press_keys(e, "x<C-s>");
    CHECK_STRING(e->message, "Not saved: protected: Permission denied");
    FILE_IS("protected", "a\n");
    press_keys(e, "<C-o>2<Enter>");
    CHECK_STRING(e->message, "Saved protected2: 1 line, 3 bytes");
    CHECK(!strstr(screen_text(e), "read-only"));
    stop_editor(e);

    /* Nothing can be created next to this one: it is written in place. */
    file_rescue_prepare();
    e = open_file("closed/open");
    press_keys(e, "x<C-s>");
    CHECK_STRING(e->message, "Saved closed/open: 1 line, 3 bytes");
    FILE_IS("closed/open", "xa\n");
    CHECK(stat("closed/open", &st) == 0 && st.st_uid == 0);
    CHECK_NUMBER(find_files("save", false), 0);
    stop_editor(e);

    /* And if there is no other place for a copy, the user decides. */
    setenv("HOME", "/", 1);
    setenv("TMPDIR", "/does/not/exist", 1);
    file_rescue_prepare();
    e = open_file("closed/open");
    press_keys(e, "y<C-s>");
    FILE_IS("closed/open", "xa\n");
    CHECK_STRING(row_of(screen_text(e), 23),
                 "No place for a safety copy:  o overwrite, a save as, Esc cancel");
    press_keys(e, "o");
    FILE_IS("closed/open", "yxa\n");
    CHECK(!doc_changed(&e->doc));
    /* The text can still be rescued only where there is a place for it. */
    {
        struct content c = editor_content(e);
        CHECK(file_rescue("closed/open", &c) == NULL);
        CHECK_NUMBER(errno, EACCES);
    }
    stop_editor(e);

    /* A file of somebody else in a directory with the sticky bit, as in /tmp. */
    e = open_file("sticky/file");
    press_keys(e, "x<C-s>o");
    FILE_IS("sticky/file", "xa\n");
    CHECK(stat("sticky/file", &st) == 0 && st.st_uid == 0);
    stop_editor(e);
}

/* These need a user with few rights. If the test runs as root, a child process becomes one. */
static void test_rights(void)
{
    pid_t child;
    int status = 0;

    if (geteuid() != 0) {
        printf("files: the test of rights needs root and was left out\n");
        return;
    }
    CHECK(chmod(dir, 0755) == 0 && mkdir("rights", 0777) == 0 && chmod("rights", 0777) == 0);
    CHECK(chdir("rights") == 0 && mkdir("closed", 0755) == 0 && mkdir("sticky", 0777) == 0);
    CHECK(chmod("sticky", 01777) == 0);
    PUT("secret", "a\n");
    PUT("protected", "a\n");
    PUT("closed/open", "a\n");
    PUT("sticky/file", "a\n");
    CHECK(chmod("secret", 0600) == 0 && chmod("closed/open", 0666) == 0 &&
          chmod("sticky/file", 0666) == 0);
    fflush(stdout);
    child = fork();
    if (child == 0) {
        failures = 0;
        CHECK(setgid(65534) == 0 && setuid(65534) == 0);
        /* The way to the directory may be closed for this user, but not this one. */
        setenv("HOME", "/proc/self/cwd", 1);
        check_rights();
        fflush(stdout);
        _exit(failures != 0);
    }
    CHECK(child > 0 && waitpid(child, &status, 0) == child && status == 0);
    CHECK(chdir("..") == 0);
}

/* The rights and the owner of a file stay, as far as the user may give them. */
static void test_keeping_rights(void)
{
    static const mode_t modes[] = {0644, 0600, 0755, 0444 | 0200, 0660, 04755, 0606};
    struct stat st;
    size_t i;

    for (i = 0; i < sizeof modes / sizeof modes[0]; i++) {
        struct editor *e;
        PUT("rights", "a\n");
        if (geteuid() == 0)
            CHECK(chown("rights", 1234, 2345) == 0);
        CHECK(chmod("rights", modes[i]) == 0);
        e = open_file("rights");
        press_keys(e, "x<C-s>");
        FILE_IS("rights", "xa\n");
        CHECK(stat("rights", &st) == 0);
        CHECK_NUMBER(st.st_mode & 07777, modes[i]);
        if (geteuid() == 0)
            CHECK(st.st_uid == 1234 && st.st_gid == 2345);
        stop_editor(e);
        unlink("rights");
    }
}

/* Long attributes stay as well, where the file system takes them. */
static void test_keeping_attributes(void)
{
#ifdef __linux__
    static char value[10000], got[sizeof value + 1];
    struct editor *e;

    memset(value, 'v', sizeof value);
    PUT("attributes", "a\n");
    if (setxattr("attributes", "user.mojan", value, sizeof value, 0) != 0)
        return;
    e = open_file("attributes");
    press_keys(e, "x<C-s>");
    FILE_IS("attributes", "xa\n");
    CHECK_NUMBER(getxattr("attributes", "user.mojan", got, sizeof got), sizeof value);
    CHECK(memcmp(got, value, sizeof value) == 0);
    stop_editor(e);
#endif
}

/* ---- failing system calls -------------------------------------------------------------------- */

static struct system_calls fast_calls; /* the real ones, but without waiting for the disk */
static struct system_calls broken;
static long calls, fail_at;
static int fail_with;
static bool fail_all;  /* all later calls of the same kind fail as well */
static int failed_kind;
static bool short_writes;

static bool must_fail(int kind)
{
    calls++;
    if (calls == fail_at || (fail_all && failed_kind == kind)) {
        failed_kind = kind;
        errno = fail_with;
        return true;
    }
    return false;
}

static int b_open(const char *p, int f, mode_t m) { return must_fail(1) ? -1 : real_calls.open(p, f, m); }
static ssize_t b_read(int fd, void *b, size_t n)
{
    if (must_fail(2))
        return -1;
    return real_calls.read(fd, b, short_writes && n > 7 ? 7 : n);
}
static ssize_t b_write(int fd, const void *b, size_t n)
{
    /* A full disk takes a part of the data first. */
    if (must_fail(3)) {
        if (n > 1 && calls == fail_at && fail_with != EINTR)
            real_calls.write(fd, b, n / 2);
        errno = fail_with;
        return -1;
    }
    return real_calls.write(fd, b, short_writes && n > 5 ? 5 : n);
}
static int b_fsync(int fd) { return must_fail(4) ? -1 : 0 * fd; }
static int b_close(int fd)
{
    int r = real_calls.close(fd);

    return must_fail(5) ? -1 : r;
}
static int b_fstat(int fd, struct stat *st) { return must_fail(6) ? -1 : real_calls.fstat(fd, st); }
static int b_stat(const char *p, struct stat *st) { return must_fail(7) ? -1 : real_calls.stat(p, st); }
static int b_access(const char *p, int m) { return must_fail(8) ? -1 : real_calls.access(p, m); }
static int b_rename(const char *a, const char *b) { return must_fail(9) ? -1 : real_calls.rename(a, b); }
static int b_link(const char *a, const char *b) { return must_fail(10) ? -1 : real_calls.link(a, b); }
static int b_unlink(const char *p) { return must_fail(11) ? -1 : real_calls.unlink(p); }
static int b_fchmod(int fd, mode_t m) { return must_fail(12) ? -1 : real_calls.fchmod(fd, m); }
static int b_fchown(int fd, uid_t u, gid_t g) { return must_fail(13) ? -1 : real_calls.fchown(fd, u, g); }
static int b_ftruncate(int fd, off_t n) { return must_fail(14) ? -1 : real_calls.ftruncate(fd, n); }
static int b_allocate(int fd, off_t a, off_t n)
{
    return must_fail(15) ? fail_with : real_calls.allocate(fd, a, n);
}
static ssize_t b_readlink(const char *p, char *out, size_t n)
{
    return must_fail(16) ? -1 : real_calls.readlink(p, out, n);
}

static int no_fsync(int fd)
{
    return fd < 0 ? -1 : 0;
}

static void break_calls(long at, int with, bool all)
{
    broken = (struct system_calls){b_open, b_read, b_write, b_fsync, b_close, b_fstat, b_stat,
                                   b_access, b_rename, b_link, b_unlink, b_fchmod, b_fchown,
                                   b_ftruncate, b_allocate, b_readlink};
    calls = failed_kind = 0;
    fail_at = at;
    fail_with = with;
    fail_all = all;
    sys = &broken;
}

/* Is the whole text `s` in the file that the message names? */
static bool text_is_in_copy(const char *message, const char *s, size_t n)
{
    char name[100] = "";
    const char *at = strstr(message, "The text is still here and in ");

    return at && sscanf(at, "The text is still here and in %99s", name) == 1 &&
           get_file(strrchr(name, '/') ? strrchr(name, '/') + 1 : name) == n &&
           memcmp(content, s, n) == 0;
}

enum { ORDINARY, NEW_FILE, HARD_LINK, MOUNTED, KINDS };

/* Something is mounted on this file, as containers do it: no other file can take its place. */
static int mounted_rename(const char *a, const char *b)
{
    if (strcmp(b, "f") == 0) {
        errno = EBUSY;
        return -1;
    }
    return b_rename(a, b);
}

/* Lets every single system call fail once, with several reasons, while a file is saved. The old
 * content or the new one is always there completely, and the program knows which. */
static void test_failing_calls(void)
{
    static const int reasons[] = {ENOSPC, EIO, EACCES, EPERM, EDQUOT, EINTR, EROFS, ENOTSUP, EBUSY};
    static const char before[] = "the old text\nof the file\n";
    static const char longer[] = "x and more than thatthe old text\nof the file\n";
    static const char shorter[] = "of the file\n";
    size_t i;
    int kind, all, size, runs = 0;
    long at;

    CHECK(mkdir("calls", 0755) == 0 && chdir("calls") == 0);
    setenv("HOME", "", 1);
    setenv("TMPDIR", "/does/not/exist", 1);
    file_rescue_prepare();
    for (kind = 0; kind < KINDS; kind++)
        for (size = 0; size < 2; size++)
            for (all = 0; all < 2; all++)
                for (i = 0; i < sizeof reasons / sizeof reasons[0]; i++) {
                    if (all && reasons[i] == EINTR)
                        continue; /* would be tried for ever */
                    for (at = 1; at < 200; at++) {
                        const char *after = size ? longer : shorter;
                        size_t after_len = size ? sizeof longer - 1 : sizeof shorter - 1, n;
                        const char *keys = size ? "x and more than that" : "<C-x>";
                        struct editor *e;
                        bool done, saved;
                        int was = failures;
                        find_files("", true);
                        if (kind != NEW_FILE)
                            put_file("f", before, sizeof before - 1);
                        if (kind == HARD_LINK)
                            CHECK(link("f", "g") == 0);
                        e = open_file("f");
                        if (kind == NEW_FILE)
                            load_doc(&e->doc, before, sizeof before - 1);
                        press_keys(e, keys);
                        break_calls(at, reasons[i], all);
                        if (kind == MOUNTED)
                            broken.rename = mounted_rename;
                        press_keys(e, "<C-s>");
                        done = calls < at;
                        sys = &fast_calls;
                        saved = strncmp(e->message, "Saved", 5) == 0;
                        n = get_file("f");
                        runs++;
                        if (done)
                            CHECK(saved);
                        if (saved) {
                            CHECK_BYTES(content, n, after, after_len);
                            CHECK(!doc_changed(&e->doc));
                        } else if (strstr(e->message, "DAMAGED")) {
                            /* Even putting back the old text failed: the new one is safe. */
                            CHECK(all && kind != NEW_FILE);
                            CHECK(doc_changed(&e->doc));
                            CHECK(strstr(e->message, "f.save") != NULL);
                            CHECK(text_is_in_copy(e->message, after, after_len));
                        } else if (strstr(e->message, "written, but the disk did not confirm it")) {
                            CHECK_BYTES(content, n, after, after_len);
                            CHECK(doc_changed(&e->doc));
                        } else {
                            if (kind == NEW_FILE)
                                CHECK(access("f", F_OK) != 0);
                            else
                                CHECK_BYTES(content, n, before, sizeof before - 1);
                            CHECK(doc_changed(&e->doc));
                            CHECK(e->question ||
                                  strncmp(e->message, "Not saved: f: ", 14) == 0);
                        }
                        /* Nothing stays behind, unless removing it is what failed. */
                        if (failed_kind != 11 && !strstr(e->message, "DAMAGED"))
                            CHECK_NUMBER(find_files(".mojan-", false) + find_files("save", false),
                                         0);
                        if (failures > was)
                            printf("kind %d, call %ld (%d), error %s, all %d, size %d: %s\n", kind,
                                   at, failed_kind, strerror(reasons[i]), all, size, e->message);
                        /* When the trouble is over, saving works. */
                        if (!saved) {
                            press_keys(e, e->question ? "o" : "<C-s>");
                            if (e->question)
                                press_keys(e, "o");
                            CHECK_NUMBER(e->question, ASK_NOTHING);
                            n = get_file("f");
                            CHECK_BYTES(content, n, after, after_len);
                            CHECK(!doc_changed(&e->doc));
                        }
                        stop_editor(e);
                        if (done || failures > was)
                            break;
                    }
                }
    CHECK(runs > 500);
    CHECK(chdir("..") == 0);
}

/* The safety copy for saving in place has its name only while it is complete. */
static int partial, complete;
static const char *wanted;
static size_t wanted_len;

static void look_at_copy(void)
{
    if (access("in_place.save", F_OK) != 0)
        return;
    if (get_file("in_place.save") == wanted_len && memcmp(content, wanted, wanted_len) == 0)
        complete++;
    else
        partial++;
}

static ssize_t watched_write(int fd, const void *b, size_t n)
{
    ssize_t r = real_calls.write(fd, b, n > 5 ? 5 : n);

    look_at_copy();
    return r;
}

static int watched_open(const char *p, int f, mode_t m)
{
    int fd = real_calls.open(p, f, m);

    look_at_copy();
    return fd;
}

static int no_link(const char *a, const char *b)
{
    (void)a;
    (void)b;
    errno = EPERM;
    return -1;
}

/* Another program writes while the copy is made. */
static int meddling_link(const char *a, const char *b)
{
    PUT("in_place", "written by another program\n");
    return real_calls.link(a, b);
}

static int broken_ftruncate(int fd, off_t n)
{
    (void)fd;
    (void)n;
    errno = EIO;
    return -1;
}

static void test_saving_in_place(void)
{
    static const char text[] = "xa text of several pieces\n";
    struct system_calls watch = fast_calls;
    struct editor *e;

    PUT("in_place", "a text of several pieces\n");
    CHECK(link("in_place", "in_place2") == 0);
    wanted = text;
    wanted_len = sizeof text - 1;
    watch.write = watched_write;
    e = open_file("in_place");
    press_keys(e, "x");
    sys = &watch;
    press_keys(e, "<C-s>");
    FILE_IS("in_place2", "xa text of several pieces\n");
    CHECK_NUMBER(partial, 0);
    CHECK(complete > 3);
    CHECK_NUMBER(find_files("in_place.save", false) + find_files(".mojan-", false), 0);

    /* Without hard links for the copy the name can be empty for a moment, but not when it counts. */
    watch.link = no_link;
    watch.open = watched_open;
    partial = complete = 0;
    press_keys(e, "<C-z><C-s><C-y><C-s>");
    partial = complete = 0;
    press_keys(e, "<C-s>");
    FILE_IS("in_place2", "xa text of several pieces\n");
    CHECK(partial <= 1 && complete > 3);
    CHECK_NUMBER(find_files("in_place.save", false) + find_files(".mojan-", false), 0);

    /* Nothing that somebody else has written meanwhile is overwritten without a question. */
    watch = fast_calls;
    watch.link = meddling_link;
    press_keys(e, "y<C-s>");
    FILE_IS("in_place2", "written by another program\n");
    CHECK_NUMBER(e->question, ASK_CHANGED);
    CHECK(doc_changed(&e->doc));
    CHECK_NUMBER(find_files("in_place.save", false) + find_files(".mojan-", false), 0);
    watch = fast_calls;
    press_keys(e, "o");
    FILE_IS("in_place2", "xya text of several pieces\n");
    CHECK(!doc_changed(&e->doc));

    /* If saving again damages the file, a text without changes is unsaved nevertheless. */
    PUT("in_place", "a file that has become longer in the meantime\n");
    watch.ftruncate = broken_ftruncate;
    press_keys(e, "<C-s>o");
    CHECK(strstr(e->message, "DAMAGED") && strstr(e->message, "in_place.save"));
    CHECK(doc_changed(&e->doc));
    FILE_IS("in_place.save", "xya text of several pieces\n");
    press_keys(e, "<C-q>");
    CHECK(!e->finished);
    sys = &fast_calls;
    press_keys(e, "<Esc><C-s>");
    FILE_IS("in_place2", "xya text of several pieces\n");
    stop_editor(e);
    CHECK(unlink("in_place.save") == 0);

    /* The copy is where the next start looks for it: next to the link that the user opens. */
    CHECK(mkdir("elsewhere", 0755) == 0 && rename("in_place", "elsewhere/file") == 0);
    CHECK(symlink("elsewhere/file", "in_place") == 0);
    watch = fast_calls;
    watch.write = watched_write;
    partial = complete = 0;
    e = open_file("in_place");
    wanted = "xya text of several pieces\n";
    wanted_len = strlen(wanted);
    sys = &watch;
    press_keys(e, "<C-s>");
    CHECK(partial == 0 && complete > 3);
    sys = &fast_calls;
    stop_editor(e);
}

/* Files that are read and written in small pieces. */
static void test_short_calls(void)
{
    struct editor *e;

    put_file("pieces", "a line that is longer than one piece\nand another one\n", 53);
    break_calls(-1, 0, false);
    short_writes = true;
    e = open_file("pieces");
    press_keys(e, "x<C-s>");
    short_writes = false;
    sys = &fast_calls;
    FILE_IS("pieces", "xa line that is longer than one piece\nand another one\n");
    stop_editor(e);
}

static void test_failing_read(void)
{
    char reason[REASON_SIZE];
    long at;
    bool done = false;

    PUT("unreadable", "text\n");
    for (at = 1; !done && at < 20; at++) {
        struct editor *e = start_editor("", 0, NULL);
        bool ok;
        break_calls(at, EIO, false);
        ok = editor_open(e, "unreadable", reason);
        done = calls < at;
        sys = &fast_calls;
        if (ok)
            CHECK_TEXT(&e->doc, "text\n");
        else
            CHECK_STRING(reason, "unreadable: Input/output error");
        stop_editor(e);
    }
    CHECK(done);
}

/* ---- too little memory ----------------------------------------------------------------------- */

/* Every allocation fails once, and then also all after it. The text is the one before or after
 * the command, never something in between, and undo still leads back. */
static void test_memory(void)
{
    static const char *const commands[] = {
        "x", "<Enter>", "<Tab>", "<Backspace>", "<Delete>", "(", "<C-a><Tab>", "<C-a><S-Tab>",
        "<C-x>", "<C-a><C-x><C-v>", "<C-a><C-c><C-v><C-v>", "<C-k><C-a>", "<paste>a\nb\nc</paste>",
        "<C-z>", "<C-z><C-z><C-y>", "<C-r>e<Enter>EEE<Enter>a", "<C-r>e<Enter>EEE<Enter>yyn",
        "<C-r>e<Enter><Enter>a", "<C-f>line<Enter><Tab>y", "<C-g>2<Enter>z", "<C-o>new name<Esc>",
        "<C-s>", "xy<C-Left>z<C-z><C-z><C-y><C-y>",
    };
    static const char text[] = "one line\n\tof (text)\nthe end\n";
    size_t i;
    int forever, press;
    long at;
    bool failed = true;

    CHECK(chdir("calls") == 0);
    for (i = 0; i < sizeof commands / sizeof commands[0]; i++)
        for (forever = 0; forever < 2; forever++)
            for (at = 0; !at || (failed && failures < 10); at++) {
                struct editor *e;
                struct replay_error error;
                const char *k = commands[i];
                char part[80], *states[40];
                size_t sizes[40], count = 0, n, first;
                bool known = false;
                char *now;
                int was = failures;
                if (strcmp(k, "<C-s>") == 0) {
                    PUT("f", text);
                    e = open_file("f");
                } else {
                    e = start_editor(text, sizeof text - 1, NULL);
                }
                e->options.syntax = language_by_name("c");
                highlight_reset(&e->doc.colours, e->options.syntax);
                editor_prepare(e);
                press_keys(e, "a<Down><End><Left>b<C-Left>");
                /* All states that the text has with enough memory. */
                {
                    struct editor *m = start_editor(text, sizeof text - 1, NULL);
                    size_t from = 0;
                    press_keys(m, "a<Down><End><Left>b<C-Left>");
                    states[count] = doc_bytes(&m->doc, &sizes[count]);
                    count++;
                    while (k[from]) {
                        size_t len = k[from] != '<' ? 1
                                     : strncmp(k + from, "<paste>", 7) == 0
                                         ? (size_t)(strstr(k + from, "</paste>") + 8 - (k + from))
                                         : strcspn(k + from, ">") + 1;
                        memcpy(part, k + from, len);
                        part[len] = '\0';
                        press_keys(m, part);
                        states[count] = doc_bytes(&m->doc, &sizes[count]);
                        count++;
                        from += len;
                    }
                    stop_editor(m);
                }
                mem_fail_after(at, forever);
                replay_run(e, k, strlen(k), &error);
                editor_prepare(e);
                failed = mem_has_failed();
                mem_fail_after(-1, false);
                now = doc_bytes(&e->doc, &n);
                if (strlen(k) == 1 || strcmp(k, "<C-a><Tab>") == 0) {
                    for (first = 0; first < count; first++)
                        known = known || (sizes[first] == n && memcmp(states[first], now, n) == 0);
                    CHECK(known);
                }
                free(now);
                for (first = 0; first < count; first++)
                    free(states[first]);
                /* All the way back and forth again; then the document still works. */
                press_keys(e, "<Esc><Esc>");
                for (press = 0; press < 20; press++)
                    press_keys(e, "<C-z>");
                CHECK_TEXT(&e->doc, "one line\n\tof (text)\nthe end\n");
                for (press = 0; press < 20; press++)
                    press_keys(e, "<C-y>");
                for (press = 0; press < 20; press++)
                    press_keys(e, "<C-z>");
                CHECK_TEXT(&e->doc, "one line\n\tof (text)\nthe end\n");
                if (failures > was)
                    printf("keys %s, allocation %ld, forever %d\n", k, at, forever);
                stop_editor(e);
                CHECK(at < 200);
            }
    CHECK(chdir("..") == 0);
}

static void test_memory_reading(void)
{
    char reason[REASON_SIZE];
    long at;
    int opened = 0;

    PUT("big", "text\nmore\n");
    for (at = 0; at < 30; at++) {
        struct editor *e = start_editor("", 0, NULL);
        bool ok;
        mem_fail_after(at, true);
        ok = editor_open(e, "big", reason);
        mem_fail_after(-1, false);
        opened += ok;
        if (ok)
            CHECK_TEXT(&e->doc, "text\nmore\n");
        else
            CHECK(strstr(reason, "big: not enough memory") == reason);
        stop_editor(e);
    }
    CHECK(opened > 0 && opened < 30);
}

int main(void)
{
    const char *base = getenv("TMPDIR");
    char command[700];

    snprintf(dir, sizeof dir, "%.500s/mojan-test-XXXXXX", base && *base ? base : "/tmp");
    if (!mkdtemp(dir) || chdir(dir) != 0) {
        perror(dir);
        return 1;
    }
    umask(022);
    test_round_trip();
    test_messages();
    test_home();
    test_existing_target();
    test_changed_by_others();
    test_links();
    test_refused();
    test_rescue();
    test_keeping_rights();
    test_keeping_attributes();
    test_rights();
    fast_calls = real_calls;
    fast_calls.fsync = no_fsync;
    sys = &fast_calls;
    test_failing_calls();
    test_saving_in_place();
    test_short_calls();
    test_failing_read();
    test_memory();
    test_memory_reading();
    if (chdir("/") == 0) {
        snprintf(command, sizeof command, "rm -rf '%s'", dir);
        if (system(command) != 0)
            printf("%s could not be removed\n", dir);
    }
    return finish("files");
}
