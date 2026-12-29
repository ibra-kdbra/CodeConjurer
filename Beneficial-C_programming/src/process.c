#include "process.h"
#include "words.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

enum { MESSAGE_LIMIT = 64 * 1024, OUTPUT_LIMIT = 1 << 20 };

/* ---- the state that the program has to find ---- */

static const int ending[] = {SIGHUP, SIGINT, SIGQUIT, SIGTERM};
enum { ENDING = sizeof ending / sizeof *ending };

static struct sigaction before_ending[ENDING];
static struct sigaction before_stop, before_child, before_pipe, before_size;
static sigset_t before_mask;
static mode_t before_umask;
static bool changed;

void remember_state(void)
{
    /* A closed standard descriptor would otherwise be given to one of our own files. */
    for (int descriptor = 0; descriptor <= 2; descriptor++)
        if (fcntl(descriptor, F_GETFD) < 0 && errno == EBADF)
            if (open("/dev/null", O_RDWR | O_CLOEXEC) != descriptor)
                _exit(EXIT_FAILURE);

    for (int i = 0; i < ENDING; i++)
        sigaction(ending[i], NULL, &before_ending[i]);
    sigaction(SIGTSTP, NULL, &before_stop);
    sigaction(SIGCHLD, NULL, &before_child);
    sigaction(SIGPIPE, NULL, &before_pipe);
    sigaction(SIGXFSZ, NULL, &before_size);
    sigprocmask(SIG_BLOCK, NULL, &before_mask);
    before_umask = umask(077);
    changed = true;

    struct sigaction action = {0};
    sigemptyset(&action.sa_mask);
    action.sa_handler = SIG_DFL;
    sigaction(SIGCHLD, &action, NULL); /* if it is ignored, nobody can wait for a child */
    action.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &action, NULL);
    sigaction(SIGXFSZ, &action, NULL);
}

static void restore_signals(void)
{
    for (int i = 0; i < ENDING; i++)
        sigaction(ending[i], &before_ending[i], NULL);
    sigaction(SIGTSTP, &before_stop, NULL);
    sigaction(SIGCHLD, &before_child, NULL);
    sigaction(SIGPIPE, &before_pipe, NULL);
    sigaction(SIGXFSZ, &before_size, NULL);
    sigprocmask(SIG_SETMASK, &before_mask, NULL);
}

/* ---- signals while a command runs ---- */

static volatile sig_atomic_t command_group;
static volatile sig_atomic_t ended_by;

static void pass_ending(int signal_number)
{
    int error = errno;
    if (!ended_by)
        ended_by = signal_number;
    if (command_group > 0)
        kill(-(pid_t)command_group, signal_number);
    errno = error;
}

/* Ctrl+Z: the command has its own process group, so it has to be stopped and continued by hand. */
static void pass_stop(int signal_number)
{
    int error = errno;
    (void)signal_number;
    if (command_group > 0)
        kill(-(pid_t)command_group, SIGSTOP);
    raise(SIGSTOP);
    if (command_group > 0)
        kill(-(pid_t)command_group, SIGCONT);
    errno = error;
}

void watch_signals(void)
{
    struct sigaction action = {0};
    sigemptyset(&action.sa_mask);
    for (int i = 0; i < ENDING; i++)
        sigaddset(&action.sa_mask, ending[i]);
    action.sa_handler = pass_ending;
    for (int i = 0; i < ENDING; i++)
        if (before_ending[i].sa_handler != SIG_IGN)
            sigaction(ending[i], &action, NULL);
    action.sa_handler = pass_stop;
    if (before_stop.sa_handler != SIG_IGN)
        sigaction(SIGTSTP, &action, NULL);
}

static void NEVER_RETURNS end_like_command(void)
{
    if (before_exit) {
        void (*clean)(void) = before_exit;
        before_exit = NULL;
        clean();
    }
    umask(before_umask);
    signal(ended_by, SIG_DFL);
    sigset_t only;
    sigemptyset(&only);
    sigaddset(&only, ended_by);
    sigprocmask(SIG_UNBLOCK, &only, NULL);
    raise(ended_by);
    _exit(128 + ended_by);
}

void stop_if_ended(void)
{
    if (ended_by)
        end_like_command();
}

void restore_state(void)
{
    if (!changed)
        return;
    /* No signal may get lost between the last look and the moment in which the old rules are in force again. */
    sigset_t waiting;
    sigemptyset(&waiting);
    for (int i = 0; i < ENDING; i++)
        sigaddset(&waiting, ending[i]);
    sigprocmask(SIG_BLOCK, &waiting, NULL);
    stop_if_ended();
    changed = false;
    umask(before_umask);
    restore_signals();
}

/* ---- running ---- */

/*
 * The messages have to be kept and shown at the same time. A compiler that would write to a terminal gets a terminal,
 * so that it decides about colours as usual; otherwise it gets a pipe.
 */
static bool open_channel(int channel[2])
{
    if (isatty(STDERR_FILENO)) {
        int ours = posix_openpt(O_RDWR | O_NOCTTY);
        if (ours >= 0) {
            const char *name = grantpt(ours) == 0 && unlockpt(ours) == 0 ? ptsname(ours) : NULL;
            int theirs = name ? open(name, O_RDWR | O_NOCTTY | O_CLOEXEC) : -1;
            struct termios mode;
            if (theirs >= 0 && tcgetattr(theirs, &mode) == 0) {
                struct winsize size;
                mode.c_oflag &= ~(tcflag_t)OPOST; /* the real terminal does this work */
                tcsetattr(theirs, TCSANOW, &mode);
                if (ioctl(STDERR_FILENO, TIOCGWINSZ, &size) == 0)
                    ioctl(theirs, TIOCSWINSZ, &size);
                fcntl(ours, F_SETFD, FD_CLOEXEC);
                channel[0] = ours;
                channel[1] = theirs;
                return true;
            }
            if (theirs >= 0)
                close(theirs);
            close(ours);
        }
    }
    if (pipe(channel) != 0)
        return false;
    fcntl(channel[0], F_SETFD, FD_CLOEXEC);
    fcntl(channel[1], F_SETFD, FD_CLOEXEC);
    return true;
}

static void NEVER_RETURNS become_command(const struct run *run, int input, int output, int messages)
{
    setpgid(0, 0);
    dup2(input, STDIN_FILENO);
    dup2(output, STDOUT_FILENO);
    dup2(messages, STDERR_FILENO);
    restore_signals();
    setenv("TMPDIR", run->temporary, 1);
    /* With these the compiler would write files of its own accord. */
    unsetenv("DEPENDENCIES_OUTPUT");
    unsetenv("SUNPRO_DEPENDENCIES");
    execvp(run->executable, (char *const *)run->command->item);
    char text[256];
    int size = snprintf(text, sizeof text, "c: cannot start the compiler: %s\n", strerror(errno));
    if (size > 0)
        write_all(STDERR_FILENO, text, (size_t)size < sizeof text ? (size_t)size : sizeof text - 1);
    _exit(127);
}

/* Moves what is there from one end of a channel into a buffer. Returns false at the end. */
static bool drain(int descriptor, struct buffer *into, size_t limit, bool show)
{
    char piece[16384];
    ssize_t got = read(descriptor, piece, sizeof piece);
    if (got < 0)
        return errno == EINTR || errno == EAGAIN;
    if (got == 0)
        return false;
    if (show)
        write_all(STDERR_FILENO, piece, (size_t)got);
    if (into && into->size < limit) {
        size_t space = limit - into->size;
        buffer_add(into, piece, (size_t)got < space ? (size_t)got : space);
    }
    return true;
}

void show_messages(const struct buffer *messages)
{
    struct buffer plain = {0};
    bool colours = isatty(STDERR_FILENO);
    const char *next = messages->data, *end = next + messages->size;
    while (next < end) {
        const char *escape = colours ? NULL : memchr(next, '\033', (size_t)(end - next));
        buffer_add(&plain, next, (size_t)((escape ? escape : end) - next));
        if (!escape)
            break;
        next = escape + 1;
        if (next < end && *next == '[') { /* a colour: ends with a letter */
            for (next++; next < end && !(*next >= '@' && *next <= '~');)
                next++;
            next += next < end;
        } else if (next < end && *next == ']') { /* a link: ends with BEL or ESC \ */
            while (next < end && *next != '\a' && *next != '\033')
                next++;
            next += next < end && *next == '\033';
            next += next < end;
        }
    }
    write_all(STDERR_FILENO, plain.data, plain.size);
}

void show_command(const char *title, const struct list *command)
{
    struct buffer line = {0};
    for (size_t i = 0; i < command->count; i++) {
        buffer_text(&line, i ? " " : "");
        buffer_text(&line, shell_quoted(command->item[i]));
    }
    note("%s: %s", title, line.data);
}

bool run_command(const struct run *run)
{
    int messages[2], output[2] = {-1, -1};
    int input = open(run->input ? run->input : "/dev/null", O_RDONLY | O_CLOEXEC);
    if (input < 0)
        fail("cannot open %s: %s", run->input ? run->input : "/dev/null", reason(errno));
    if (!open_channel(messages))
        fail("cannot start the compiler: %s", reason(errno));
    if (run->output) {
        if (pipe(output) != 0)
            fail("cannot start the compiler: %s", reason(errno));
        fcntl(output[0], F_SETFD, FD_CLOEXEC);
        fcntl(output[1], F_SETFD, FD_CLOEXEC);
    }

    size_t said_before = run->messages ? run->messages->size : 0;

    /* Signals wait until the process group is known. */
    sigset_t waiting, normal;
    sigemptyset(&waiting);
    for (int i = 0; i < ENDING; i++)
        sigaddset(&waiting, ending[i]);
    sigaddset(&waiting, SIGTSTP);
    sigprocmask(SIG_BLOCK, &waiting, &normal);
    stop_if_ended();
    pid_t child = fork();
    if (child < 0)
        fail("cannot start the compiler: %s", reason(errno));
    if (child == 0)
        become_command(run, input, run->output ? output[1] : messages[1], messages[1]);
    setpgid(child, child);
    command_group = child;
    sigprocmask(SIG_SETMASK, &normal, NULL);

    close(input);
    close(messages[1]);
    if (run->output)
        close(output[1]);

    struct pollfd open_ends[2] = {{messages[0], POLLIN, 0}, {output[0], POLLIN, 0}};
    int status = 0;
    bool running = true;
    struct timespec now, patience = {0, 0};
    while (running) {
        /* Usually the end of both channels wakes us up. The time limit is for helpers that keep them open. */
        int ready = poll(open_ends, 2, open_ends[0].fd < 0 && open_ends[1].fd < 0 ? 1 : 50);
        if (ready > 0) {
            if (open_ends[0].revents && !drain(open_ends[0].fd, run->messages, MESSAGE_LIMIT, !run->silent))
                open_ends[0].fd = -1;
            if (open_ends[1].revents && !drain(open_ends[1].fd, run->output, OUTPUT_LIMIT, false))
                open_ends[1].fd = -1;
        }
        if (ready <= 0 || (open_ends[0].fd < 0 && open_ends[1].fd < 0)) {
            pid_t done = waitpid(child, &status, WNOHANG);
            running = done == 0 || (done < 0 && errno == EINTR);
        }
        /* A helper that does not listen to the signal gets one that it cannot ignore. */
        if (ended_by) {
            clock_gettime(CLOCK_MONOTONIC, &now);
            if (!patience.tv_sec)
                patience = (struct timespec){now.tv_sec + (now.tv_nsec >= 500000000), (now.tv_nsec + 500000000) % 1000000000};
            else if (compare_times(now, patience) > 0)
                kill(-child, SIGKILL);
        }
    }
    /* Whatever arrived between the last look and the end of the command. */
    for (int i = 0; i < 2; i++)
        while (open_ends[i].fd >= 0 && poll(&open_ends[i], 1, 0) > 0)
            if (!drain(open_ends[i].fd, i ? run->output : run->messages, i ? OUTPUT_LIMIT : MESSAGE_LIMIT,
                       i == 0 && !run->silent))
                open_ends[i].fd = -1;
    close(messages[0]);
    if (run->output)
        close(output[0]);

    if (ended_by) {
        kill(-child, SIGKILL); /* helpers that outlived the command itself */
        command_group = 0;
        stop_if_ended();
    }
    command_group = 0;
    if (WIFSIGNALED(status) && !run->silent)
        say("%s was ended by signal %d (%s)", base_name(run->executable), WTERMSIG(status), strsignal(WTERMSIG(status)));
    if (WIFEXITED(status) && WEXITSTATUS(status) != 0 && !run->silent && run->messages && run->messages->size == said_before)
        say("%s ended with status %d and did not say why", base_name(run->executable), WEXITSTATUS(status));
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
