/* The whole program on a pseudo terminal. A small shell in between starts it in its own process
 * group, as a real shell does. Nothing waits for a fixed time: every step goes on as soon as what it
 * waits for has happened, and gives up after LIMIT_MS. */
#include "support.h"
#include "vt.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define LIMIT_MS 20000

static const char *program;
static char dir[600];

struct run {
    int master;          /* the terminal */
    int tell, hear;      /* pipes to and from the shell */
    pid_t shell, editor;
    struct vt screen;
    struct termios before;
    bool answers;        /* the terminal tells where its cursor is */
    bool stopped, ended;
    int status;          /* of the editor, from waitpid() */
};

struct setup {
    int rows, cols;
    const char *term, *locale, *colours, *options;
    long file_limit;     /* bytes, 0: none */
};
static const struct setup usual = {24, 80, "xterm-256color", "C.UTF-8", NULL, NULL, 0};

static int64_t now_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* ---- the shell in between -------------------------------------------------------------------- */

static void set_or_not(const char *name, const char *value)
{
    if (value)
        setenv(name, value, 1);
    else
        unsetenv(name);
}

static void shell(int hear, int tell, const struct setup *s, char **args)
{
    pid_t editor;
    int status;
    char command;

    signal(SIGTTOU, SIG_IGN);
    signal(SIGHUP, SIG_IGN);
    editor = fork();
    if (editor == 0) {
        struct rlimit none = {0, 0}, files = {(rlim_t)s->file_limit, (rlim_t)s->file_limit};
        setpgid(0, 0);
        tcsetpgrp(0, getpid());
        signal(SIGTTOU, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        setrlimit(RLIMIT_CORE, &none);
        if (s->file_limit)
            setrlimit(RLIMIT_FSIZE, &files);
        set_or_not("TERM", s->term);
        set_or_not("LC_ALL", s->locale);
        set_or_not("NO_COLOR", s->colours);
        set_or_not("COLORTERM", NULL);
        set_or_not("MOJAN_OPTIONS", s->options);
        execv(program, args);
        _exit(127);
    }
    setpgid(editor, editor);
    tcsetpgrp(0, editor);
    if (write(tell, &editor, sizeof editor) != sizeof editor)
        _exit(1);
    for (;;) {
        if (waitpid(editor, &status, WUNTRACED) != editor)
            _exit(1);
        tcsetpgrp(0, getpid());
        if (write(tell, &status, sizeof status) != sizeof status || !WIFSTOPPED(status))
            _exit(0);
        /* Any byte brings the editor back to the foreground, as "fg" does. */
        if (read(hear, &command, 1) != 1)
            _exit(0);
        tcsetpgrp(0, editor);
        kill(-editor, SIGCONT);
    }
}

static struct run *start(const struct setup *s, ...)
{
    struct run *r = calloc(1, sizeof *r);
    char *args[10] = {(char *)program};
    struct winsize size = {(unsigned short)s->rows, (unsigned short)s->cols, 0, 0};
    int to[2], from[2], n = 1;
    va_list list;

    va_start(list, s);
    while ((args[n] = va_arg(list, char *)) != NULL)
        n++;
    va_end(list);
    r->master = posix_openpt(O_RDWR | O_NOCTTY);
    CHECK(r->master >= 0 && grantpt(r->master) == 0 && unlockpt(r->master) == 0);
    fcntl(r->master, F_SETFD, FD_CLOEXEC);
    CHECK(ioctl(r->master, TIOCSWINSZ, &size) == 0);
    CHECK(tcgetattr(r->master, &r->before) == 0);
    CHECK(pipe(to) == 0 && pipe(from) == 0);
    fflush(stdout);
    r->shell = fork();
    if (r->shell == 0) {
        int fd;
        setsid();
        fd = open(ptsname(r->master), O_RDWR);
        if (fd < 0)
            _exit(1);
        dup2(fd, 0);
        dup2(fd, 1);
        dup2(fd, 2);
        if (fd > 2)
            close(fd);
        close(to[1]);
        close(from[0]);
        close(r->master); /* or closing the other one would not end the terminal */
        fcntl(to[0], F_SETFD, FD_CLOEXEC);
        fcntl(from[1], F_SETFD, FD_CLOEXEC);
        shell(to[0], from[1], s, args);
    }
    close(to[0]);
    close(from[1]);
    r->tell = to[1];
    r->hear = from[0];
    CHECK(read(r->hear, &r->editor, sizeof r->editor) == sizeof r->editor);
    vt_init(&r->screen, s->rows ? s->rows : 24, s->cols ? s->cols : 80);
    fcntl(r->master, F_SETFL, O_NONBLOCK);
    return r;
}

/* Lets the terminal work for a moment. False if nothing more will come. */
static bool pump(struct run *r, bool read_screen, int wait)
{
    struct pollfd p[2] = {{r->hear, POLLIN, 0}, {r->master, POLLIN, 0}};
    char buf[65536];

    if (poll(p, read_screen && r->master >= 0 ? 2 : 1, wait) <= 0)
        return !r->ended;
    if (p[1].revents & POLLIN) {
        ssize_t n = read(r->master, buf, sizeof buf);
        unsigned asked = r->screen.questions;
        if (n > 0)
            vt_feed(&r->screen, buf, (size_t)n);
        if (r->answers && r->screen.questions != asked) {
            snprintf(buf, sizeof buf, "\033[%d;%dR", r->screen.row + 1, r->screen.col + 1);
            CHECK(write(r->master, buf, strlen(buf)) > 0);
        }
        return true; /* first everything that was written, then the end */
    }
    if (p[0].revents & POLLIN) {
        if (read(r->hear, &r->status, sizeof r->status) == sizeof r->status) {
            r->stopped = WIFSTOPPED(r->status);
            r->ended = !r->stopped;
        }
        return true;
    }
    if (p[0].revents)
        r->ended = true;
    if (p[1].revents && !r->ended)
        poll(NULL, 0, 1); /* the terminal has been closed, and the end will be reported soon */
    return !r->ended;
}

static void send_bytes(struct run *r, const char *s, size_t n)
{
    int64_t end = now_ms() + LIMIT_MS;

    while (n > 0 && now_ms() < end && !r->ended) {
        ssize_t put = write(r->master, s, n > 1000 ? 1000 : n);
        if (put > 0) {
            s += put;
            n -= (size_t)put;
        }
        pump(r, true, put > 0 ? 0 : 1);
    }
    CHECK_NUMBER(n, 0);
}

static void type(struct run *r, const char *s)
{
    send_bytes(r, s, strlen(s));
}

#define UNTIL(r, condition)                                                                        \
    do {                                                                                           \
        int64_t end = now_ms() + LIMIT_MS;                                                         \
        while (!(condition) && now_ms() < end && pump(r, true, 50))                                \
            ;                                                                                      \
        if (!(condition))                                                                          \
            fail(__FILE__, __LINE__, #condition);                                                  \
    } while (0)
#define SHOWS(r, row, text) UNTIL(r, strstr(vt_row(&(r)->screen, row), text) != NULL)

static bool same_modes(const struct termios *a, const struct termios *b)
{
    return a->c_iflag == b->c_iflag && a->c_oflag == b->c_oflag && a->c_cflag == b->c_cflag &&
           a->c_lflag == b->c_lflag && memcmp(a->c_cc, b->c_cc, sizeof a->c_cc) == 0;
}

/* Everything about the terminal is as before the start. */
static void check_restored(struct run *r, int line)
{
    struct termios t;

    CHECK(tcgetattr(r->master, &t) == 0);
    if (!same_modes(&t, &r->before))
        fail(__FILE__, line, "modes of the terminal are as before");
    if (r->screen.other_screen || r->screen.paste || !r->screen.wrap || !r->screen.cursor ||
        strcmp(r->screen.look, "0") != 0)
        fail(__FILE__, line, "the terminal is as before");
    if (r->screen.errors)
        fail(__FILE__, line, "only known sequences");
}
#define RESTORED(r) check_restored(r, __LINE__)

static void stop(struct run *r)
{
    UNTIL(r, r->ended);
    if (!r->ended)
        kill(r->editor, SIGKILL);
    if (r->master >= 0)
        close(r->master);
    close(r->tell);
    close(r->hear);
    waitpid(r->shell, NULL, 0);
    vt_free(&r->screen);
    free(r);
}

#define ENDS_WITH_STATUS(r, code)                                                                  \
    do {                                                                                           \
        UNTIL(r, (r)->ended);                                                                      \
        CHECK(WIFEXITED((r)->status));                                                             \
        CHECK_NUMBER(WEXITSTATUS((r)->status), code);                                              \
    } while (0)
#define ENDS_BY_SIGNAL(r, sig)                                                                     \
    do {                                                                                           \
        UNTIL(r, (r)->ended);                                                                      \
        CHECK(WIFSIGNALED((r)->status));                                                           \
        CHECK_NUMBER(WTERMSIG((r)->status), sig);                                                  \
    } while (0)

/* ---- files ----------------------------------------------------------------------------------- */

static void put_file(const char *name, const char *s, size_t n)
{
    FILE *f = fopen(name, "wb");

    CHECK(f && fwrite(s, 1, n, f) == n);
    if (f)
        fclose(f);
}

static char *get_file(const char *name, size_t *n)
{
    FILE *f = fopen(name, "rb");
    char *s = malloc(8 << 20);

    *n = f ? fread(s, 1, (8 << 20) - 1, f) : 0;
    s[*n] = '\0';
    if (f)
        fclose(f);
    else
        strcpy(s, "(no such file)"), *n = strlen(s);
    return s;
}

static void check_file(int line, const char *name, const char *wanted)
{
    size_t n;
    char *s = get_file(name, &n);

    check_bytes(__FILE__, line, name, s, n, wanted, strlen(wanted));
    free(s);
}
#define FILE_IS(name, text) check_file(__LINE__, name, text)

/* ---- tests ----------------------------------------------------------------------------------- */

static void test_type_and_save(void)
{
    struct run *r = start(&usual, "a.txt", NULL);
    struct termios t;

    SHOWS(r, 23, "New file");
    CHECK(r->screen.other_screen && r->screen.paste && !r->screen.wrap);
    CHECK(tcgetattr(r->master, &t) == 0 && !(t.c_lflag & (ECHO | ICANON | ISIG)));
    type(r, "hello");
    SHOWS(r, 0, "hello");
    type(r, "\r\033[15~w\xc3\xb6rld\033[A\033OF!");
    SHOWS(r, 1, "w\xc3\xb6rld");
    SHOWS(r, 0, "hello!");
    CHECK_STRING(vt_row(&r->screen, 2), "~");
    type(r, "\x13"); /* Ctrl+S and Ctrl+Q have to reach the program */
    SHOWS(r, 23, "Saved a.txt: 2 lines, 14 bytes");
    FILE_IS("a.txt", "hello!\nw\xc3\xb6rld\n");
    type(r, "\x11");
    ENDS_WITH_STATUS(r, 0);
    RESTORED(r);
    CHECK_STRING(vt_row(&r->screen, 0), "");
    stop(r);
}

static void test_resizing(void)
{
    struct run *r = start(&usual, "resize.txt", NULL);
    struct random random = {3};
    char wanted[400] = "";
    int i;

    SHOWS(r, 23, "New file");
    /* A question is still there after the size has changed. */
    type(r, "\x07" "1");
    SHOWS(r, 23, "Go to line: 1");
    r->screen.errors = 0;
    for (i = 0; i < 300; i++) {
        struct winsize size = {(unsigned short)(1 + random_below(&random, 40)),
                               (unsigned short)(1 + random_below(&random, 120)), 0, 0};
        char c = (char)('a' + i % 26);
        if (i == 0)
            type(r, "\033");
        CHECK(ioctl(r->master, TIOCSWINSZ, &size) == 0);
        vt_resize(&r->screen, size.ws_row, size.ws_col);
        if (i > 20) {
            send_bytes(r, &c, 1);
            strncat(wanted, &c, 1);
        }
        pump(r, true, 50);
    }
    {
        struct winsize size = {24, 80, 0, 0};
        CHECK(ioctl(r->master, TIOCSWINSZ, &size) == 0);
        vt_resize(&r->screen, 24, 80);
    }
    strcat(wanted, "\n");
    type(r, "\x13");
    SHOWS(r, 23, "Saved resize.txt");
    /* While sizes change, a picture for the last one may arrive at the next one. */
    r->screen.errors = 0;
    FILE_IS("resize.txt", wanted);
    type(r, "\x11");
    ENDS_WITH_STATUS(r, 0);
    RESTORED(r);
    stop(r);
}

static void test_question_and_size(void)
{
    struct run *r = start(&usual, NULL);
    struct winsize size = {10, 40, 0, 0};

    SHOWS(r, 23, "Ctrl+S save");
    type(r, "\x07" "1");
    SHOWS(r, 23, "Go to line: 1");
    CHECK(ioctl(r->master, TIOCSWINSZ, &size) == 0);
    vt_resize(&r->screen, 10, 40);
    SHOWS(r, 9, "Go to line: 1");
    /* A single Esc is recognised without a further key. */
    type(r, "\033");
    UNTIL(r, !strstr(vt_row(&r->screen, 9), "Go to line"));
    type(r, "\x11");
    ENDS_WITH_STATUS(r, 0);
    CHECK_NUMBER(r->screen.errors, 0);
    stop(r);
}

/* Every signal: the text is kept, the terminal is restored, the end is that by the signal. */
static void test_signals(void)
{
    static const int signals[] = {SIGHUP, SIGINT, SIGQUIT, SIGTERM, SIGUSR1, SIGUSR2, SIGALRM,
                                  SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL, SIGXCPU, SIGVTALRM};
    size_t i;

    for (i = 0; i < sizeof signals / sizeof signals[0]; i++) {
        struct run *r;
        put_file("sig.txt", "old\n", 4);
        unlink("sig.txt.save");
        r = start(&usual, "sig.txt", NULL);
        SHOWS(r, 0, "old");
        type(r, "new ");
        SHOWS(r, 0, "new old");
        kill(r->editor, signals[i]);
        ENDS_BY_SIGNAL(r, signals[i]);
        RESTORED(r);
        FILE_IS("sig.txt", "old\n");
        FILE_IS("sig.txt.save", "new old\n");
        stop(r);
    }
    /* The next start tells about the file. */
    {
        struct run *r = start(&usual, "sig.txt", NULL);
        SHOWS(r, 23, "Text from an interrupted session is in sig.txt.save");
        kill(r->editor, SIGTERM);
        ENDS_BY_SIGNAL(r, SIGTERM);
        RESTORED(r);
        stop(r);
        CHECK(access("sig.txt.save.1", F_OK) != 0); /* nothing was changed */
    }
    {
        struct run *r = start(&usual, NULL);
        SHOWS(r, 23, "Ctrl+S save");
        type(r, "nameless");
        SHOWS(r, 0, "nameless");
        kill(r->editor, SIGTERM);
        ENDS_BY_SIGNAL(r, SIGTERM);
        SHOWS(r, 0, "mojan: unsaved text is in mojan.save");
        FILE_IS("mojan.save", "nameless\n");
        stop(r);
    }
}

static void test_closed_terminal(void)
{
    struct run *r;
    int64_t began;

    put_file("closed.txt", "old\n", 4);
    r = start(&usual, "closed.txt", NULL);
    SHOWS(r, 0, "old");
    type(r, "new ");
    SHOWS(r, 0, "new old");
    close(r->master);
    r->master = -1;
    began = now_ms();
    ENDS_BY_SIGNAL(r, SIGHUP);
    CHECK(now_ms() - began < 5000);
    FILE_IS("closed.txt.save", "new old\n");
    stop(r);
}

/* A terminal that takes nothing: the program neither hangs nor loses text. */
static void test_blocked_terminal(void)
{
    struct run *r;
    char *text = malloc(200000);
    int i;
    int64_t end;

    for (i = 0; i < 200000; i++)
        text[i] = i % 80 == 79 ? '\n' : (char)('a' + i / 80 % 26);
    put_file("blocked.txt", text, 200000);
    r = start(&usual, "blocked.txt", NULL);
    SHOWS(r, 0, "aaaa");
    for (i = 0; i < 300; i++)
        if (write(r->master, i % 2 ? "\033[6~" : "x", i % 2 ? 4 : 1) < 0)
            break;
    end = now_ms() + 300;
    while (now_ms() < end)
        pump(r, false, 50);
    CHECK(!r->ended);
    kill(r->editor, SIGTERM);
    end = now_ms() + LIMIT_MS;
    while (!r->ended && now_ms() < end)
        pump(r, false, 50);
    CHECK(r->ended && WIFSIGNALED(r->status) && WTERMSIG(r->status) == SIGTERM);
    CHECK(access("blocked.txt.save", F_OK) == 0);
    {
        struct termios t;
        CHECK(tcgetattr(r->master, &t) == 0 && same_modes(&t, &r->before));
    }
    free(text);
    stop(r);
}

static void test_small_sizes(void)
{
    static const int sizes[][2] = {{1, 1}, {2, 5}, {3, 1}, {1, 80}};
    size_t i;

    for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        struct setup s = usual;
        struct run *r;
        s.rows = sizes[i][0];
        s.cols = sizes[i][1];
        unlink("small.txt");
        r = start(&s, "small.txt", NULL);
        UNTIL(r, r->screen.pictures > 0);
        type(r, "abc\rd\x06" "a\t\033[A\x13");
        UNTIL(r, access("small.txt", F_OK) == 0);
        type(r, "\x11");
        ENDS_WITH_STATUS(r, 0);
        FILE_IS("small.txt", "abc\nd\n");
        RESTORED(r);
        stop(r);
    }
}

static void test_unknown_size(void)
{
    struct setup s = usual;
    struct run *r;

    s.rows = s.cols = 0;
    unlink("zero.txt");
    r = start(&s, "zero.txt", NULL);
    vt_resize(&r->screen, 30, 90);
    r->answers = true;
    type(r, "abc");
    SHOWS(r, 28, "zero.txt *");
    CHECK(strlen(vt_row(&r->screen, 28)) == 90);
    type(r, "\x13\x11");
    ENDS_WITH_STATUS(r, 0);
    FILE_IS("zero.txt", "abc\n");
    RESTORED(r);
    stop(r);

    /* No answer: 24 x 80, and the keys typed until then count. */
    r = start(&s, "zero.txt", NULL);
    type(r, "x");
    SHOWS(r, 22, "zero.txt *");
    SHOWS(r, 0, "xabc");
    type(r, "\x13\x11");
    ENDS_WITH_STATUS(r, 0);
    FILE_IS("zero.txt", "xabc\n");
    RESTORED(r);
    stop(r);
}

static void test_suspending(void)
{
    struct run *r = start(&usual, "stop.txt", NULL);
    struct termios t;

    SHOWS(r, 23, "New file");
    type(r, "one ");
    SHOWS(r, 0, "one");
    kill(r->editor, SIGTSTP);
    UNTIL(r, r->stopped);
    RESTORED(r);
    /* Another program shows something and changes the modes; then the editor comes back. */
    vt_feed(&r->screen, "rubbish", 7);
    r->stopped = false;
    CHECK(write(r->tell, "c", 1) == 1);
    SHOWS(r, 0, "one");
    CHECK(tcgetattr(r->master, &t) == 0 && !(t.c_lflag & ICANON));
    type(r, "two ");
    SHOWS(r, 0, "one two");
    type(r, "\033z");
    UNTIL(r, r->stopped);
    RESTORED(r);
    r->stopped = false;
    CHECK(write(r->tell, "c", 1) == 1);
    UNTIL(r, r->screen.other_screen);
    type(r, "three\x13");
    SHOWS(r, 23, "Saved");
    /* SIGSTOP cannot be caught: after SIGCONT the screen is drawn again. */
    kill(r->editor, SIGSTOP);
    UNTIL(r, r->stopped);
    vt_feed(&r->screen, "\033[1;1Hrubbish", 13);
    r->stopped = false;
    CHECK(write(r->tell, "c", 1) == 1);
    SHOWS(r, 0, "one two three");
    type(r, "\x11");
    ENDS_WITH_STATUS(r, 0);
    RESTORED(r);
    FILE_IS("stop.txt", "one two three\n");
    stop(r);
}

/* 1 MB, with and without the marks of a paste. */
static void test_paste(void)
{
    size_t n = 1 << 20, i, got;
    char *text = malloc(n + 20), *saved;
    int marks;

    for (marks = 0; marks < 2; marks++) {
        struct run *r;
        int64_t began;
        for (i = 0; i < n; i++)
            text[i] = "  if (a[0]) f(\"x\", 'y');\r"[i % 25];
        text[n - 1] = '\r';
        unlink("paste.c");
        r = start(&usual, "paste.c", NULL);
        SHOWS(r, 23, "New file");
        began = now_ms();
        if (marks)
            type(r, "\033[200~");
        send_bytes(r, text, n);
        if (marks)
            type(r, "\033[201~");
        type(r, "\x13");
        SHOWS(r, 23, "Saved paste.c: ");
        if (getenv("MOJAN_TEST_TIMES"))
            printf("1 MB %s marks: %d ms\n", marks ? "with" : "without", (int)(now_ms() - began));
        saved = get_file("paste.c", &got);
        for (i = 0; i < n; i++)
            if (text[i] == '\r')
                text[i] = '\n';
        CHECK_BYTES(saved, got, text, n);
        free(saved);
        /* All of it is one step. */
        type(r, "\x1a");
        if (marks)
            SHOWS(r, 22, "Line 1, Col 1");
        kill(r->editor, SIGKILL);
        UNTIL(r, r->ended);
        stop(r);
    }
    free(text);
}

/* Killed at any moment while saving: the file has the old or the new content, completely. A file
 * with a second name is written in place; then the complete text can be in the copy instead. */
static void test_killed_while_saving(bool in_place)
{
    struct random random = {11};
    size_t n = 3 << 20, got, copied;
    char *text = malloc(n + 1);
    int i, fresh = 0, mixed = 0;

    memset(text + 1, 'a', n);
    for (i = 80; i < (int)n; i += 80)
        text[i] = '\n';
    text[n] = '\n';
    text[0] = 'x';
    for (i = 0; i < 25; i++) {
        struct run *r;
        struct timespec wait = {0, (long)random_below(&random, 40) * 1000000};
        char *now, *copy;
        bool whole;
        unlink("kill2.txt");
        put_file("kill.txt", text + 1, n);
        if (in_place)
            CHECK(link("kill.txt", "kill2.txt") == 0);
        r = start(&usual, "kill.txt", NULL);
        SHOWS(r, 0, "aaaa");
        type(r, "x");
        SHOWS(r, 0, "xaaaa");
        type(r, "\x13");
        nanosleep(&wait, NULL);
        kill(r->editor, SIGKILL);
        UNTIL(r, r->ended);
        now = get_file("kill.txt", &got);
        copy = get_file("kill.txt.save", &copied);
        whole = copied == n + 1 && memcmp(copy, text, n + 1) == 0;
        /* A copy with this name is never a part of the text. */
        CHECK(whole || access("kill.txt.save", F_OK) != 0);
        CHECK(!whole || in_place);
        fresh += got == n + 1;
        if (!(got == n && memcmp(now, text + 1, n) == 0) &&
            !(got == n + 1 && memcmp(now, text, n + 1) == 0)) {
            CHECK(whole);
            mixed++;
        }
        unlink("kill.txt.save");
        free(now);
        free(copy);
        stop(r);
    }
    if (getenv("MOJAN_TEST_TIMES"))
        printf("killed while saving%s: %d of 25 had the new content, %d a part of it\n",
               in_place ? " in place" : "", fresh, mixed);
    free(text);
}

static void test_file_limit(void)
{
    struct setup s = usual;
    struct run *r;

    s.file_limit = 4096;
    put_file("limit.txt", "old\n", 4);
    r = start(&s, "limit.txt", NULL);
    SHOWS(r, 0, "old");
    {
        char *big = malloc(5000);
        memset(big, 'b', 5000);
        send_bytes(r, big, 5000);
        free(big);
    }
    type(r, "\x13");
    SHOWS(r, 23, "Not saved: limit.txt: file larger than the limit for this process");
    FILE_IS("limit.txt", "old\n");
    type(r, "\x11\x11\x11");
    ENDS_WITH_STATUS(r, 0);
    RESTORED(r);
    stop(r);
}

static void test_options(void)
{
    struct setup s = usual;
    struct run *r;
    int row, col;

    put_file("o.c", "int a = 1; // x\n", 16);
    r = start(&s, "+1:5", "o.c", NULL);
    SHOWS(r, 22, "Line 1, Col 5");
    CHECK_STRING(vt_look(&r->screen, 0, 0), "0;38;5;31");
    type(r, "\x11");
    ENDS_WITH_STATUS(r, 0);
    stop(r);

    s.colours = "1"; /* NO_COLOR */
    r = start(&s, "--osc52", "o.c", NULL);
    SHOWS(r, 0, "int a");
    type(r, "\x06" "a\t\x03");
    UNTIL(r, r->screen.clip[0] != '\0');
    CHECK_STRING(r->screen.clip, "52;c;aW50IGEgPSAxOyAvLyB4Cg==");
    for (row = 0; row < 24; row++)
        for (col = 0; col < 80; col++) {
            const char *look = vt_look(&r->screen, row, col);
            CHECK(strcmp(look, "0") == 0 || strcmp(look, "0;7") == 0 || strcmp(look, "0;1;4;7") == 0);
        }
    type(r, "\x11");
    ENDS_WITH_STATUS(r, 0);
    CHECK_NUMBER(r->screen.errors, 0);
    stop(r);

    s = usual;
    s.locale = "C";
    s.options = "--tab-width 8 --no-autoclose";
    s.term = "linux";
    r = start(&s, "o.c", NULL);
    SHOWS(r, 23, "Note: the locale is not UTF-8");
    CHECK_STRING(vt_look(&r->screen, 0, 0), "0;36");
    type(r, "\t(");
    SHOWS(r, 0, "        (int a");
    type(r, "\x11" "d");
    ENDS_WITH_STATUS(r, 0);
    stop(r);
    /* A rescued text is more important than that. */
    put_file("o.c.save", "x\n", 2);
    r = start(&s, "o.c", NULL);
    SHOWS(r, 23, "Text from an interrupted session is in o.c.save");
    type(r, "\x11");
    ENDS_WITH_STATUS(r, 0);
    stop(r);
    unlink("o.c.save");

    /* An error before the start does not touch the terminal. */
    r = start(&usual, ".", NULL);
    ENDS_WITH_STATUS(r, 1);
    UNTIL(r, strstr(vt_row(&r->screen, 0), "mojan: .: is a directory") != NULL);
    CHECK(!r->screen.other_screen && r->screen.pictures == 0);
    RESTORED(r);
    stop(r);
}

/* Unusual names never reach the terminal as control sequences. */
static void test_strange_name(void)
{
    struct run *r = start(&usual, "\033]0;x\007\n\xff.c", NULL);

    SHOWS(r, 22, "^[]0;x^G^J<ff>.c");
    type(r, "a\x13");
    SHOWS(r, 23, "Saved ^[]0;x^G^J<ff>.c: 1 line, 2 bytes");
    type(r, "\x11");
    ENDS_WITH_STATUS(r, 0);
    RESTORED(r);
    stop(r);
}

int main(int argc, char **argv)
{
    const char *base = getenv("TMPDIR");
    char command[700];

    if (argc != 2)
        return 2;
    program = realpath(argv[1], NULL); /* the test works in another directory */
    if (!program) {
        perror(argv[1]);
        return 1;
    }
    signal(SIGPIPE, SIG_IGN);
    snprintf(dir, sizeof dir, "%.500s/mojan-test-XXXXXX", base && *base ? base : "/tmp");
    if (!mkdtemp(dir) || chdir(dir) != 0) {
        perror(dir);
        return 1;
    }
    setenv("HOME", dir, 1);
    test_type_and_save();
    test_resizing();
    test_question_and_size();
    test_signals();
    test_closed_terminal();
    test_blocked_terminal();
    test_small_sizes();
    test_unknown_size();
    test_suspending();
    test_paste();
    test_killed_while_saving(false);
    test_killed_while_saving(true);
    test_file_limit();
    test_options();
    test_strange_name();
    if (chdir("/") == 0) {
        snprintf(command, sizeof command, "rm -rf '%s'", dir);
        if (system(command) != 0)
            printf("%s could not be removed\n", dir);
    }
    return finish("terminal");
}
