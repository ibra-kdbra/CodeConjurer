#include "terminal.h"

#include "number.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

/* Undoes TERMINAL_BEGIN. The first mark ends a picture that was cut off. Not every
 * terminal has a second screen. Without one, the old contents are lost, but the
 * prompt of the shell should not appear in the middle of the last picture. */
#define TERMINAL_END \
    "\033[?2026l\033[0m\033[H\033[J\033[?2004l\033[?7h\033[?25h\033[?1049l"

/* How long a terminal that does not read may delay the end, in nanoseconds. */
#define PATIENCE INT64_C(1000000000)

static const int watched[TERMINAL_SIGNALS] = {
    SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGTSTP, SIGCONT, SIGWINCH
};

/* Set by the signal handler. Signals can only arrive in terminal_wait() and
 * terminal_take_again(), so terminal_news() reads and clears these without a race. */
static volatile sig_atomic_t noted_deadly, noted_stop, noted_continued, noted_resized;

static void note_signal(int number)
{
    switch (number) {
    case SIGTSTP:
        noted_stop = 1;
        break;
    case SIGCONT:
        noted_continued = 1;
        break;
    case SIGWINCH:
        noted_resized = 1;
        break;
    default:
        noted_deadly = number;
        break;
    }
}

struct terminal_news terminal_news(void)
{
    struct terminal_news news = { noted_deadly, noted_stop != 0, noted_continued != 0, noted_resized != 0 };
    noted_deadly = noted_stop = noted_continued = noted_resized = 0;
    return news;
}

static int64_t clock_time(void)
{
    struct timespec time = { 0, 0 };
    (void)clock_gettime(CLOCK_MONOTONIC, &time);
    return (int64_t)time.tv_sec * 1000000000 + time.tv_nsec;
}

static bool same_modes(const struct termios *a, const struct termios *b)
{
    return a->c_iflag == b->c_iflag && a->c_oflag == b->c_oflag && a->c_cflag == b->c_cflag
        && a->c_lflag == b->c_lflag && memcmp(a->c_cc, b->c_cc, sizeof a->c_cc) == 0;
}

static bool set_modes(int file, const struct termios *modes)
{
    /* TCSANOW: waiting for the output could take for ever, and input that is
     * still unread belongs to the program that reads next. */
    while (tcsetattr(file, TCSANOW, modes) != 0)
        if (errno != EINTR)
            return false;
    return true;
}

/*
 * Looks at both channels before anything is changed, because they usually are the
 * same terminal. Settings that are not our own ones are the ones to put back.
 */
static bool look_at_channels(struct terminal *terminal)
{
    for (int i = 0; i < terminal->channels; ++i) {
        struct channel *channel = &terminal->channel[i];
        /* c_cc can have more entries than the system fills. With musl the others
         * keep what was there before, and same_modes() looks at all of them. */
        struct termios modes = { 0 };
        int flags = fcntl(channel->file, F_GETFL);

        if (flags == -1 || tcgetattr(channel->file, &modes) != 0)
            return false;
        if (!channel->changed || !same_modes(&modes, &channel->ours))
            channel->found = modes;
        if (!channel->changed || (flags & O_NONBLOCK) == 0)
            channel->flags = flags;
    }
    return true;
}

static bool set_channels(struct terminal *terminal)
{
    for (int i = 0; i < terminal->channels; ++i) {
        struct channel *channel = &terminal->channel[i];
        struct termios modes = channel->found;

        modes.c_lflag &= ~(tcflag_t)(ICANON | ECHO | ECHONL | IEXTEN);
        /* Without keys Ctrl-C has to stay a signal, or nothing could end the
         * program. With keys it is one of them. */
        if (terminal->has_keys)
            modes.c_lflag &= ~(tcflag_t)ISIG;
        modes.c_iflag &= ~(tcflag_t)(IXON | IXOFF);
        modes.c_cc[VMIN] = 1;
        modes.c_cc[VTIME] = 0;

        channel->changed = true;
        if (!set_modes(channel->file, &modes) || tcgetattr(channel->file, &channel->ours) != 0
            || fcntl(channel->file, F_SETFL, channel->flags | O_NONBLOCK) == -1)
            return false;
    }
    return true;
}

/* Any request to change the terminal stops a program in the background. This one
 * changes nothing, and after it the modes are not those of the shell's prompt.
 * A signal that ends the program also ends the waiting. */
static bool wait_for_foreground(void)
{
    while (tcflow(STDOUT_FILENO, TCOON) != 0)
        if (errno != EINTR || noted_deadly != 0)
            return errno == EINTR;
    return true;
}

bool terminal_enter(struct terminal *terminal)
{
    if (!wait_for_foreground())
        return false;

    terminal->channels = 1;
    terminal->channel[0] = (struct channel){ .file = STDOUT_FILENO };
    terminal->has_keys = isatty(STDIN_FILENO) == 1;
    if (terminal->has_keys)
        terminal->channel[terminal->channels++] = (struct channel){ .file = STDIN_FILENO };
    if (!look_at_channels(terminal))
        return false;

    sigset_t blocked;
    sigemptyset(&blocked);
    for (int i = 0; i < TERMINAL_SIGNALS; ++i)
        sigaddset(&blocked, watched[i]);
    if (sigprocmask(SIG_BLOCK, &blocked, &terminal->mask_before) != 0)
        return false;
    terminal->mask_waiting = terminal->mask_before;
    for (int i = 0; i < TERMINAL_SIGNALS; ++i) {
        struct sigaction action = { .sa_handler = note_signal };

        sigdelset(&terminal->mask_waiting, watched[i]);
        sigemptyset(&action.sa_mask);
        (void)sigaction(watched[i], NULL, &terminal->action_before[i]);
        /* Whoever started the program with a signal switched off wants that. */
        if (terminal->action_before[i].sa_handler != SIG_IGN || watched[i] == SIGWINCH
            || watched[i] == SIGCONT)
            (void)sigaction(watched[i], &action, NULL);
    }
    terminal->active = true;
    terminal->written = false;

    if (!set_channels(terminal)) {
        int reason = errno;
        terminal_leave(terminal);
        errno = reason;
        return false;
    }
    return true;
}

bool terminal_take_again(struct terminal *terminal)
{
    sigset_t mask;

    /* `kill` must work on a program that is stopped here in the background. */
    if (sigprocmask(SIG_SETMASK, &terminal->mask_waiting, &mask) != 0)
        return false;
    bool foreground = wait_for_foreground();
    int reason = errno;
    (void)sigprocmask(SIG_SETMASK, &mask, NULL);
    errno = reason;
    if (!foreground)
        return false;
    return noted_deadly != 0 || (look_at_channels(terminal) && set_channels(terminal));
}

static void put_back_screen(struct terminal *terminal)
{
    static const char end[] = TERMINAL_END;
    size_t sent = 0;
    int64_t last_moment = clock_time() + PATIENCE;

    while (sent < sizeof end - 1) {
        ptrdiff_t count = terminal_write(terminal, end + sent, sizeof end - 1 - sent);
        if (count < 0)
            return; /* the terminal is gone */
        sent += (size_t)count;
        if (count == 0) {
            int64_t left = last_moment - clock_time();
            fd_set output;
            struct timespec time = { 0, 0 };
            if (left <= 0)
                return;
            time.tv_sec = (time_t)(left / 1000000000);
            time.tv_nsec = (long)(left % 1000000000);
            FD_ZERO(&output);
            FD_SET(STDOUT_FILENO, &output);
            (void)pselect(STDOUT_FILENO + 1, NULL, &output, NULL, &time, NULL);
        }
    }
}

void terminal_leave(struct terminal *terminal)
{
    sigset_t background;

    if (!terminal->active)
        return;
    terminal->active = false;

    /* The program can be in the background here, after a surprising stop and
     * `kill`. It must then not be stopped once more on its way out. */
    sigemptyset(&background);
    sigaddset(&background, SIGTTOU);
    (void)sigprocmask(SIG_BLOCK, &background, NULL);

    if (terminal->written)
        put_back_screen(terminal);
    for (int i = terminal->channels - 1; i >= 0; --i) {
        struct channel *channel = &terminal->channel[i];
        pid_t owner = tcgetpgrp(channel->file);

        if (!channel->changed)
            continue;
        /* In the background the terminal belongs to the shell, which has already
         * set the modes that it needs. */
        if (owner == -1 || owner == getpgrp())
            (void)set_modes(channel->file, &channel->found);
        (void)fcntl(channel->file, F_SETFL, channel->flags);
        channel->changed = false;
    }

    for (int i = 0; i < TERMINAL_SIGNALS; ++i)
        (void)sigaction(watched[i], &terminal->action_before[i], NULL);
    (void)sigprocmask(SIG_SETMASK, &terminal->mask_before, NULL);
}

void terminal_stop(bool everybody)
{
    (void)kill(everybody ? 0 : getpid(), SIGTSTP);
}

void terminal_die(int signal_number)
{
    struct sigaction action = { .sa_handler = SIG_DFL };
    sigset_t mask;

    sigemptyset(&action.sa_mask);
    (void)sigaction(signal_number, &action, NULL);
    sigemptyset(&mask);
    sigaddset(&mask, signal_number);
    (void)sigprocmask(SIG_UNBLOCK, &mask, NULL);
    (void)raise(signal_number);
}

static int size_from_environment(const char *name, int otherwise)
{
    const char *value = getenv(name);
    uint64_t number;

    if (value == NULL || number_whole(value, 1, INT32_MAX, &number) != NUMBER_GOOD)
        return otherwise;
    return (int)number;
}

void terminal_size(int *columns, int *rows)
{
    struct winsize size;

    *columns = *rows = 0;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0) {
        *columns = size.ws_col;
        *rows = size.ws_row;
    }
    if (*columns == 0)
        *columns = size_from_environment("COLUMNS", 80);
    if (*rows == 0)
        *rows = size_from_environment("LINES", 24);
    if (*columns > TERMINAL_LARGEST)
        *columns = TERMINAL_LARGEST;
    if (*rows > TERMINAL_LARGEST)
        *rows = TERMINAL_LARGEST;
}

bool terminal_wait(const struct terminal *terminal, bool output, int64_t time)
{
    struct timespec limit = { 0, 0 };
    fd_set reading, writing;

    if (time > 0) {
        limit.tv_sec = (time_t)(time / 1000000000);
        limit.tv_nsec = (long)(time % 1000000000);
    }
    FD_ZERO(&reading);
    FD_ZERO(&writing);
    if (terminal->has_keys)
        FD_SET(STDIN_FILENO, &reading);
    if (output)
        FD_SET(STDOUT_FILENO, &writing);
    /* The only place where signals get through. After one, nothing is read before
     * the caller has looked at it: the program may be in the background now, and
     * reading would stop it again. */
    return pselect(STDOUT_FILENO + 1, &reading, &writing, NULL, &limit, &terminal->mask_waiting) > 0
        && terminal->has_keys && FD_ISSET(STDIN_FILENO, &reading);
}

ptrdiff_t terminal_read(struct terminal *terminal, unsigned char *bytes, size_t size)
{
    if (!terminal->has_keys)
        return 0;
    ssize_t count = read(STDIN_FILENO, bytes, size);
    if (count > 0)
        return count;
    if (count < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
        return 0;
    terminal->has_keys = false; /* the end, or a terminal that is gone */
    return 0;
}

ptrdiff_t terminal_write(struct terminal *terminal, const char *bytes, size_t size)
{
    ssize_t count = write(STDOUT_FILENO, bytes, size);
    if (count >= 0) {
        terminal->written = terminal->written || count > 0;
        return count;
    }
    return errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK ? 0 : -1;
}
