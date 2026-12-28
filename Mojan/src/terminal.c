#include "terminal.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define START "\033[?1049h\033[?2004h\033[?7l\033[0m"
/* A program may have been killed in the middle of a sequence; the first character ends it.
 * The last row is cleared for terminals without a second screen. */
#define STOP "\033[0m\033[?2004l\033[?7h\033[?25h\033[999;1H\033[K\033[?1049l"
/* How long the end may wait for a terminal that is busy. */
#define STOP_MS 300

static int in_fd = -1, out_fd = -1;
static bool out_waits; /* writing to out_fd may block */
static struct termios before;
static volatile sig_atomic_t active;

int64_t clock_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* ---- terminal -------------------------------------------------------------------------------- */

/* Opens the terminal behind `fd` once more. O_NONBLOCK belongs to the open file and not to the
 * descriptor: set on the inherited one, it would stay behind in the shell. */
static int open_again(int fd, int flags)
{
    struct stat a, b;
    const char *name = ttyname(fd);
    int again;

    if (name) {
        again = open(name, flags | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
        if (again >= 0 && fstat(fd, &a) == 0 && fstat(again, &b) == 0 && a.st_rdev == b.st_rdev)
            return again;
        if (again >= 0)
            close(again);
    }
    /* After `su` the device may belong to somebody else, but this name always works. */
    if (tcgetpgrp(fd) != -1)
        return open("/dev/tty", flags | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    return -1;
}

bool terminal_open(char reason[256])
{
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        snprintf(reason, 256, "standard %s is not a terminal",
                 isatty(STDIN_FILENO) ? "output" : "input");
        return false;
    }
    if (tcgetattr(STDIN_FILENO, &before) != 0) {
        snprintf(reason, 256, "terminal: %s", strerror(errno));
        return false;
    }
    in_fd = open_again(STDIN_FILENO, O_RDONLY);
    if (in_fd < 0)
        in_fd = STDIN_FILENO; /* it is read only after poll() has found something */
    out_fd = open_again(STDOUT_FILENO, O_WRONLY);
    if (out_fd < 0) {
        out_fd = STDOUT_FILENO;
        out_waits = true;
    }
    return true;
}

int terminal_input(void)
{
    return in_fd;
}

int terminal_output(void)
{
    return out_fd;
}

ptrdiff_t terminal_write(const char *s, size_t n)
{
    ssize_t put;

    if (out_waits) {
        struct pollfd p = {out_fd, POLLOUT, 0};
        if (poll(&p, 1, 0) <= 0)
            return 0;
        if (n > 128)
            n = 128; /* as much as a terminal that is ready takes without waiting */
    }
    put = write(out_fd, s, n);
    if (put >= 0)
        return put;
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? 0 : -1;
}

/* Writes everything unless that takes too long. */
static void write_for(const char *s, size_t n, int ms)
{
    int64_t end = clock_ms() + ms;

    while (n > 0) {
        struct pollfd p = {out_fd, POLLOUT, 0};
        ptrdiff_t put = terminal_write(s, n);
        int64_t left = end - clock_ms();
        if (put < 0)
            return;
        s += put;
        n -= (size_t)put;
        if (n == 0 || left <= 0)
            return;
        if (put == 0)
            poll(&p, 1, left < 20 ? (int)left : 20);
    }
}

bool terminal_start(void)
{
    struct termios raw = before;

    raw.c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    raw.c_oflag &= ~(tcflag_t)OPOST;
    raw.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    raw.c_cflag &= ~(tcflag_t)(CSIZE | PARENB);
    raw.c_cflag |= CS8;
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    /* In the background this stops the program until it is in the foreground again. */
    while (tcsetattr(in_fd, TCSANOW, &raw) != 0)
        if (errno != EINTR || signals_end())
            return false;
    active = 1;
    write_for(START, sizeof START - 1, 1000);
    return true;
}

void terminal_stop(void)
{
    sigset_t block, old;

    if (!active)
        return;
    active = 0;
    write_for(STOP, sizeof STOP - 1, STOP_MS);
    /* Without this, a program that is in the background by now would be stopped here. */
    sigemptyset(&block);
    sigaddset(&block, SIGTTOU);
    sigprocmask(SIG_BLOCK, &block, &old);
    while (tcsetattr(in_fd, TCSANOW, &before) != 0 && errno == EINTR)
        ;
    sigprocmask(SIG_SETMASK, &old, NULL);
}

bool terminal_size(int *rows, int *cols)
{
    struct winsize size;

    if (ioctl(out_fd, TIOCGWINSZ, &size) != 0 || size.ws_row == 0 || size.ws_col == 0)
        return false;
    *rows = size.ws_row;
    *cols = size.ws_col;
    return true;
}

void terminal_say(const char *text)
{
    if (isatty(STDERR_FILENO)) {
        write_for(text, strlen(text), STOP_MS);
    } else {
        fputs(text, stderr);
        fflush(stderr);
    }
}

/* ---- signals --------------------------------------------------------------------------------- */

static int wake[2] = {-1, -1};
static volatile sig_atomic_t end_signal, stop_signal, continue_signal, resize_signal;
static void (*crash_hook)(void);

static void wake_up(void)
{
    int saved = errno;
    ssize_t ignored = write(wake[1], "", 1);

    (void)ignored; /* a full pipe wakes up as well */
    errno = saved;
}

static void on_end(int sig)
{
    if (!end_signal)
        end_signal = sig;
    wake_up();
}

static void on_other(int sig)
{
    if (sig == SIGTSTP)
        stop_signal = 1;
    else if (sig == SIGCONT)
        continue_signal = 1;
    else
        resize_signal = 1;
    wake_up();
}

static void on_crash(int sig)
{
    /* SA_RESETHAND: if this fails too, the program ends at once. */
    terminal_stop();
    if (crash_hook)
        crash_hook();
    signals_die(sig);
}

static void set_handler(int sig, void (*handler)(int), int flags)
{
    struct sigaction action;

    memset(&action, 0, sizeof action);
    action.sa_handler = handler;
    action.sa_flags = flags;
    sigemptyset(&action.sa_mask);
    sigaction(sig, &action, NULL);
}

static bool is_ignored(int sig)
{
    struct sigaction action;

    return sigaction(sig, NULL, &action) == 0 && action.sa_handler == SIG_IGN;
}

void signals_catch(void (*crashed)(void))
{
    static const int ending[] = {
        SIGHUP, SIGINT, SIGQUIT, SIGTERM, SIGUSR1, SIGUSR2, SIGALRM, SIGVTALRM, SIGPROF, SIGXCPU,
#ifdef SIGPOLL
        SIGPOLL,
#endif
#ifdef SIGPWR
        SIGPWR,
#endif
#ifdef SIGSTKFLT
        SIGSTKFLT,
#endif
    };
    static const int crashing[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT, SIGTRAP, SIGSYS};
    static char stack[65536]; /* the ordinary one may be full */
    stack_t other;
    size_t i;

    crash_hook = crashed;
    if (pipe(wake) == 0) {
        for (i = 0; i < 2; i++) {
            fcntl(wake[i], F_SETFL, O_NONBLOCK);
            fcntl(wake[i], F_SETFD, FD_CLOEXEC);
        }
    }
    for (i = 0; i < sizeof ending / sizeof ending[0]; i++)
        if (!is_ignored(ending[i])) /* as with nohup */
            set_handler(ending[i], on_end, 0);
#if defined(SIGRTMIN) && defined(SIGRTMAX)
    {
        int sig;
        for (sig = SIGRTMIN; sig <= SIGRTMAX; sig++)
            set_handler(sig, on_end, 0);
    }
#endif
    memset(&other, 0, sizeof other);
    other.ss_sp = stack;
    other.ss_size = sizeof stack;
    sigaltstack(&other, NULL);
    for (i = 0; i < sizeof crashing / sizeof crashing[0]; i++)
        set_handler(crashing[i], on_crash, SA_ONSTACK | SA_RESETHAND | SA_NODEFER);
    set_handler(SIGTSTP, on_other, SA_RESTART);
    set_handler(SIGCONT, on_other, SA_RESTART);
    set_handler(SIGWINCH, on_other, SA_RESTART);
    /* These become errors of write(), which are treated where they happen. */
    set_handler(SIGPIPE, SIG_IGN, 0);
#ifdef SIGXFSZ
    set_handler(SIGXFSZ, SIG_IGN, 0);
#endif
}

int signals_input(void)
{
    return wake[0];
}

void signals_drain(void)
{
    char buf[64];

    while (read(wake[0], buf, sizeof buf) > 0)
        ;
}

int signals_end(void)
{
    return end_signal;
}

static bool take(volatile sig_atomic_t *flag)
{
    /* A signal that comes in between must not get lost: the caller looks at the state of things
     * only after this. */
    if (!*flag)
        return false;
    *flag = 0;
    return true;
}

bool signals_take_stop(void)
{
    return take(&stop_signal);
}

bool signals_take_continue(void)
{
    return take(&continue_signal);
}

bool signals_take_resize(void)
{
    return take(&resize_signal);
}

void signals_stop_here(bool group)
{
    set_handler(SIGTSTP, SIG_DFL, 0);
    if (group)
        kill(0, SIGTSTP);
    else
        raise(SIGTSTP);
    /* Here the program goes on after SIGCONT. */
    set_handler(SIGTSTP, on_other, SA_RESTART);
    stop_signal = 0;
}

void signals_die(int sig)
{
    sigset_t only;

    set_handler(sig, SIG_DFL, 0);
    sigemptyset(&only);
    sigaddset(&only, sig);
    sigprocmask(SIG_UNBLOCK, &only, NULL);
    raise(sig);
    _exit(128 + sig);
}
