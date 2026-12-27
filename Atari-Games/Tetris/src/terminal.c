#include "terminal.h"

#include <errno.h>
#include <signal.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static struct termios original;
static volatile sig_atomic_t entered;
static volatile sig_atomic_t end_asked, stop_asked, resumed, resized;
static sigset_t while_waiting; /* the signals that stay blocked during pselect() */

/* Signals that ask for the end. Without a handler each of them would leave the terminal unusable. */
static const int ending[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGALRM, SIGUSR1, SIGUSR2, SIGVTALRM, SIGPROF, SIGXCPU};
/* Errors of the program itself. */
static const int crashing[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGSYS};

enum {
    ENDING = sizeof ending / sizeof ending[0],
    CRASHING = sizeof crashing / sizeof crashing[0]
};

static void write_all(const char *text, size_t length)
{
    while (length > 0) {
        const ssize_t written = write(STDOUT_FILENO, text, length);
        if (written < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN) {
                /* Another program left the terminal non-blocking. */
                fd_set writable;
                FD_ZERO(&writable);
                FD_SET(STDOUT_FILENO, &writable);
                select(STDOUT_FILENO + 1, NULL, &writable, NULL, NULL);
                continue;
            }
            return; /* the terminal has gone; reading will tell */
        }
        text += written;
        length -= (size_t)written;
    }
}

static void on_signal(int number)
{
    switch (number) {
    case SIGTSTP:
        stop_asked = 1;
        break;
    case SIGCONT:
        resumed = 1;
        break;
    case SIGWINCH:
        resized = 1;
        break;
    default:
        end_asked = 1;
        break;
    }
}

/* Uses only functions that are allowed in a handler. SA_RESETHAND lets the second signal end the program. */
static void on_crash(int number)
{
    terminal_leave();
    raise(number);
}

bool terminal_available(void)
{
    return isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
}

static void handle(int number, void (*handler)(int), int flags)
{
    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_handler = handler;
    action.sa_flags = flags;
    sigfillset(&action.sa_mask);
    sigaction(number, &action, NULL);
}

bool terminal_open(void)
{
    if (tcgetattr(STDIN_FILENO, &original) != 0)
        return false;

    /* All these signals are blocked except while the program waits. So none is missed between the
     * look at the flags and the call that waits. */
    sigset_t blocked;
    sigemptyset(&blocked);
    for (int i = 0; i < ENDING; i++)
        sigaddset(&blocked, ending[i]);
    sigaddset(&blocked, SIGTSTP);
    sigaddset(&blocked, SIGCONT);
    sigaddset(&blocked, SIGWINCH);
    sigprocmask(SIG_BLOCK, &blocked, &while_waiting);
    for (int i = 0; i < ENDING; i++)
        sigdelset(&while_waiting, ending[i]);
    sigdelset(&while_waiting, SIGTSTP);
    sigdelset(&while_waiting, SIGCONT);
    sigdelset(&while_waiting, SIGWINCH);

    for (int i = 0; i < ENDING; i++)
        handle(ending[i], on_signal, 0);
    handle(SIGTSTP, on_signal, 0);
    handle(SIGCONT, on_signal, 0);
    handle(SIGWINCH, on_signal, 0);
    handle(SIGPIPE, SIG_IGN, 0);
    for (int i = 0; i < CRASHING; i++)
        handle(crashing[i], on_crash, SA_RESETHAND | SA_NODEFER);
    return true;
}

bool terminal_enter(void)
{
    static const char second_screen[] = "\033[?1049h", sequences[] = "\033[?25l\033[2J";
    struct termios single_keys = original;
    single_keys.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    single_keys.c_iflag &= ~(tcflag_t)(IXON);
    single_keys.c_cc[VMIN] = 1;
    single_keys.c_cc[VTIME] = 0;
    const bool there = entered;
    entered = 1;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &single_keys) != 0) {
        const int error = errno;
        terminal_leave();
        errno = error;
        return false;
    }
    if (!there) /* a second time would replace the stored place of the cursor */
        write_all(second_screen, sizeof second_screen - 1);
    write_all(sequences, sizeof sequences - 1);
    return true;
}

void terminal_leave(void)
{
    static const char sequences[] = "\033[0m\033[?25h\033[?1049l";
    if (!entered)
        return;
    entered = 0;
    write_all(sequences, sizeof sequences - 1);
    tcflush(STDIN_FILENO, TCIFLUSH); /* the last keys of the game are not meant for the shell */
    tcsetattr(STDIN_FILENO, TCSANOW, &original);
}

void terminal_stop(void)
{
    sigset_t only_stop;
    sigemptyset(&only_stop);
    sigaddset(&only_stop, SIGTSTP);
    handle(SIGTSTP, SIG_DFL, 0);
    raise(SIGTSTP);
    sigprocmask(SIG_UNBLOCK, &only_stop, NULL); /* the program stops here */
    sigprocmask(SIG_BLOCK, &only_stop, NULL);
    handle(SIGTSTP, on_signal, 0);
}

static bool take(volatile sig_atomic_t *flag)
{
    const bool set = *flag != 0;
    *flag = 0;
    return set;
}

TerminalEvents terminal_wait(int64_t microseconds)
{
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(STDIN_FILENO, &readable);
    struct timespec limit;
    if (microseconds >= 0) {
        limit.tv_sec = (time_t)(microseconds / 1000000);
        limit.tv_nsec = (long)(microseconds % 1000000) * 1000;
    }
    const int ready = pselect(STDIN_FILENO + 1, &readable, NULL, NULL, microseconds >= 0 ? &limit : NULL,
                              &while_waiting);
    TerminalEvents events;
    events.input = ready > 0;
    events.end = take(&end_asked);
    events.stop = take(&stop_asked);
    events.resumed = take(&resumed);
    events.resized = take(&resized);
    return events;
}

bool terminal_read(unsigned char *bytes, size_t size, size_t *count)
{
    ssize_t result;
    do {
        result = read(STDIN_FILENO, bytes, size);
    } while (result < 0 && errno == EINTR);
    *count = result > 0 ? (size_t)result : 0;
    return result > 0 || (result < 0 && errno == EAGAIN);
}

void terminal_write(const char *text, size_t length)
{
    if (length > 0)
        write_all(text, length);
}

void terminal_size(int *columns, int *rows)
{
    struct winsize size;
    *columns = 80;
    *rows = 24;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col > 0 && size.ws_row > 0) {
        *columns = size.ws_col;
        *rows = size.ws_row;
    }
}

int64_t clock_now(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000;
}
