#include "session.h"

#include "check.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

const char *program_file;

enum event_kind { EVENT_STARTED, EVENT_STOPPED, EVENT_ENDED };

struct event {
    enum event_kind kind;
    int value;
    int flags;
    int processor_time;
};

static void must(bool good, const char *what)
{
    if (!good) {
        perror(what);
        exit(1);
    }
}

static long long milliseconds_now(void)
{
    struct timespec time;
    must(clock_gettime(CLOCK_MONOTONIC, &time) == 0, "clock_gettime");
    return (long long)time.tv_sec * 1000 + time.tv_nsec / 1000000;
}

/* Splits at spaces and appends to a list that ends with NULL. */
static void split(char *text, char **list, int size, int *count)
{
    for (char *word = strtok(text, " "); word != NULL; word = strtok(NULL, " ")) {
        must(*count < size - 1, "too many words");
        list[(*count)++] = word;
    }
    list[*count] = NULL;
}

/* In the child: becomes the program. */
static void execute(const char *arguments, const char *extra, const char *environment)
{
    static char argument_text[1000], environment_text[1000];
    char *argument_list[60], *environment_list[20];
    int count = 1, environment_count = 0;

    (void)snprintf(argument_text, sizeof argument_text, "%s", arguments);
    (void)snprintf(environment_text, sizeof environment_text, "%s",
                   environment != NULL ? environment : "LC_ALL=C.UTF-8");
    argument_list[0] = (char *)(size_t)program_file;
    split(argument_text, argument_list, 59, &count);
    if (extra != NULL) {
        argument_list[count++] = (char *)(size_t)extra;
        argument_list[count] = NULL;
    }
    split(environment_text, environment_list, 20, &environment_count);
    execve(program_file, argument_list, environment_list);
    perror(program_file);
    _exit(126);
}

/* SIGQUIT leaves one in the current folder otherwise. */
static void no_core_file(void)
{
    struct rlimit none = { 0, 0 };
    (void)setrlimit(RLIMIT_CORE, &none);
}

static int status_of(int status)
{
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);
}

struct run run_program(const char *arguments, const char *extra, const char *environment)
{
    struct run run = { 0 };
    int output[2], errors[2], status;
    size_t room = 1 << 16, error_size = 0;

    must(pipe(output) == 0 && pipe(errors) == 0, "pipe");
    (void)fflush(stdout);
    pid_t child = fork();
    must(child != -1, "fork");
    if (child == 0) {
        no_core_file();
        int nothing = open("/dev/null", O_RDONLY);
        dup2(nothing, STDIN_FILENO);
        dup2(output[1], STDOUT_FILENO);
        dup2(errors[1], STDERR_FILENO);
        close(nothing);
        close(output[0]);
        close(output[1]);
        close(errors[0]);
        close(errors[1]);
        execute(arguments, extra, environment);
    }
    close(output[1]);
    close(errors[1]);

    run.output = malloc(room);
    must(run.output != NULL, "malloc");
    struct pollfd files[2] = { { output[0], POLLIN, 0 }, { errors[0], POLLIN, 0 } };
    while (files[0].fd != -1 || files[1].fd != -1) {
        must(poll(files, 2, -1) != -1 || errno == EINTR, "poll");
        if (files[0].fd != -1 && files[0].revents != 0) {
            if (run.size + 65536 > room) {
                room *= 2;
                run.output = realloc(run.output, room);
                must(run.output != NULL, "realloc");
            }
            ssize_t got = read(output[0], run.output + run.size, room - run.size - 1);
            if (got > 0)
                run.size += (size_t)got;
            else
                files[0].fd = -1;
        }
        if (files[1].fd != -1 && files[1].revents != 0) {
            char bytes[500];
            ssize_t got = read(errors[0], bytes, sizeof bytes);
            if (got > 0 && error_size + (size_t)got < sizeof run.errors) {
                memcpy(run.errors + error_size, bytes, (size_t)got);
                error_size += (size_t)got;
            } else if (got <= 0) {
                files[1].fd = -1;
            }
        }
    }
    run.output[run.size] = '\0';
    close(output[0]);
    close(errors[0]);
    must(waitpid(child, &status, 0) == child, "waitpid");
    run.status = status_of(status);
    return run;
}

void run_free(struct run *run)
{
    free(run->output);
    run->output = NULL;
}

static void tell(int events, enum event_kind kind, int value, int flags)
{
    struct event event = { kind, value, flags, 0 };
    struct rusage usage;

    if (kind == EVENT_ENDED && getrusage(RUSAGE_CHILDREN, &usage) == 0)
        event.processor_time = (int)((usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1000
                                     + (usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1000);
    must(write(events, &event, sizeof event) == (ssize_t)sizeof event, "event");
}

/* The part of the shell. `terminal` is the end that programs use. */
static void shell(const struct launch *launch, const char *terminal_name, int events, int commands,
                  int errors)
{
    must(setsid() != -1, "setsid");
    int terminal = open(terminal_name, O_RDWR);
    must(terminal != -1, terminal_name);
#ifdef TIOCSCTTY
    (void)ioctl(terminal, TIOCSCTTY, 0);
#endif
    /* A shell uses the terminal while others are in the foreground, and has to
     * survive its end here to tell what became of the program. */
    (void)signal(SIGTTOU, SIG_IGN);
    (void)signal(SIGHUP, SIG_IGN);

    pid_t program = fork();
    must(program != -1, "fork");
    if (program == 0) {
        no_core_file();
        (void)setpgid(0, 0);
        if (!launch->background)
            must(tcsetpgrp(terminal, getpid()) == 0, "tcsetpgrp");
        (void)signal(SIGTTOU, SIG_DFL);
        (void)signal(SIGHUP, SIG_DFL);
        dup2(terminal, STDOUT_FILENO);
        dup2(errors, STDERR_FILENO);
        if (launch->input == INPUT_TERMINAL) {
            dup2(terminal, STDIN_FILENO);
        } else if (launch->input == INPUT_NOTHING) {
            int nothing = open("/dev/null", O_RDONLY);
            dup2(nothing, STDIN_FILENO);
            close(nothing);
        } else {
            close(STDIN_FILENO);
        }
        close(terminal);
        close(errors);
        close(events);
        close(commands);
        if (launch->memory != 0) {
            struct rlimit limit = { launch->memory, launch->memory };
            must(setrlimit(RLIMIT_AS, &limit) == 0, "setrlimit");
        }
        execute(launch->arguments, NULL, launch->environment);
    }
    (void)setpgid(program, program);
    close(errors);
    tell(events, EVENT_STARTED, (int)program, 0);

    for (;;) {
        int status;
        char command;

        must(waitpid(program, &status, WUNTRACED) == program, "waitpid");
        if (!WIFSTOPPED(status)) {
            tell(events, EVENT_ENDED, status_of(status), fcntl(terminal, F_GETFL));
            _exit(0);
        }
        (void)tcsetpgrp(terminal, getpgrp());
        tell(events, EVENT_STOPPED, WSTOPSIG(status), fcntl(terminal, F_GETFL));
        if (read(commands, &command, 1) != 1) {
            (void)kill(-program, SIGKILL);
            _exit(0);
        }
        if (command == 'f')
            (void)tcsetpgrp(terminal, program);
        (void)kill(-program, SIGCONT);
    }
}

void session_start(struct session *session, const struct launch *launch)
{
    int events[2], commands[2], errors[2];
    struct winsize size = { .ws_col = (unsigned short)launch->columns, .ws_row = (unsigned short)launch->rows };

    memset(session, 0, sizeof *session);
    session->terminal = posix_openpt(O_RDWR | O_NOCTTY);
    must(session->terminal != -1 && grantpt(session->terminal) == 0 && unlockpt(session->terminal) == 0,
         "pseudo terminal");
    const char *name = ptsname(session->terminal);
    must(name != NULL, "ptsname");
    session->other_end = open(name, O_RDWR | O_NOCTTY);
    must(session->other_end != -1, name);
    must(ioctl(session->terminal, TIOCSWINSZ, &size) == 0, "window size");
    must(tcgetattr(session->other_end, &session->modes) == 0, "tcgetattr");
    must(pipe(events) == 0 && pipe(commands) == 0 && pipe(errors) == 0, "pipe");
    screen_start(&session->screen, launch->screen_columns != 0 ? launch->screen_columns : launch->columns,
                 launch->screen_rows != 0 ? launch->screen_rows : launch->rows);
    session->screen.on_picture = launch->on_picture;
    session->screen.data = launch->data;

    (void)fflush(stdout);
    session->shell = fork();
    must(session->shell != -1, "fork");
    if (session->shell == 0) {
        close(session->terminal);
        close(session->other_end);
        close(events[0]);
        close(commands[1]);
        close(errors[0]);
        shell(launch, name, events[1], commands[0], errors[1]);
    }
    close(events[1]);
    close(commands[0]);
    close(errors[1]);
    session->events = events[0];
    session->commands = commands[1];
    session->error_output = errors[0];

    while (session->program == 0 && !session->ended)
        session_listen(session, 10);
}

static void take_event(struct session *session)
{
    struct event event;

    if (read(session->events, &event, sizeof event) != (ssize_t)sizeof event) {
        close(session->events);
        session->events = -1;
        return;
    }
    switch (event.kind) {
    case EVENT_STARTED:
        session->program = event.value;
        return;
    case EVENT_STOPPED:
        session->stopped = true;
        ++session->stops;
        break;
    case EVENT_ENDED:
        session->ended = true;
        session->status = event.value;
        session->processor_time = event.processor_time;
        break;
    }
    session->flags_changed = (event.flags & O_NONBLOCK) != 0;
}

static bool take_output(struct session *session)
{
    char bytes[65536];
    ssize_t got = read(session->terminal, bytes, sizeof bytes);
    size_t size = got > 0 ? (size_t)got : 0;

    if (size == 0)
        return false;
    screen_write(&session->screen, bytes, size);

    size_t kept = sizeof session->last - 1;
    if (size >= kept) {
        memcpy(session->last, bytes + size - kept, kept);
        session->last_size = kept;
    } else {
        size_t old = session->last_size + size > kept ? kept - size : session->last_size;
        memmove(session->last, session->last + session->last_size - old, old);
        memcpy(session->last + old, bytes, size);
        session->last_size = old + size;
    }
    session->last[session->last_size] = '\0';
    return true;
}

static void take_errors(struct session *session)
{
    ssize_t got = read(session->error_output, session->errors + session->error_size,
                       sizeof session->errors - 1 - session->error_size);
    if (got > 0) {
        session->error_size += (size_t)got;
    } else {
        close(session->error_output);
        session->error_output = -1;
    }
}

/* Waits for at most this time and takes what is there. */
static void listen_once(struct session *session, int milliseconds)
{
    struct pollfd files[3] = {
        { session->deaf ? -1 : session->terminal, POLLIN, 0 },
        { session->events, POLLIN, 0 },
        { session->error_output, POLLIN, 0 },
    };

    if (poll(files, 3, milliseconds) <= 0)
        return;
    if ((files[0].revents & POLLIN) != 0)
        (void)take_output(session);
    if (files[1].revents != 0)
        take_event(session);
    if (files[2].revents != 0)
        take_errors(session);
}

void session_listen(struct session *session, int milliseconds)
{
    long long end = milliseconds_now() + milliseconds;

    for (;;) {
        long long left = end - milliseconds_now();
        if (left <= 0)
            break;
        listen_once(session, (int)left);
    }
}

bool session_until(struct session *session, bool (*condition)(const struct session *, long),
                   long number, int milliseconds)
{
    long long end = milliseconds_now() + milliseconds;

    while (!condition(session, number)) {
        long long left = end - milliseconds_now();
        if (left <= 0)
            return false;
        listen_once(session, (int)left);
    }
    return true;
}

static bool has_pictures(const struct session *session, long number)
{
    return session->screen.pictures >= number;
}

bool session_pictures(struct session *session, long number)
{
    return session_until(session, has_pictures, session->screen.pictures + number, PLENTY);
}

static bool is_between(const struct session *session, long number)
{
    (void)number;
    return !session->screen.in_picture;
}

bool session_between(struct session *session)
{
    return session_until(session, is_between, 0, PLENTY);
}

static bool has_clearings(const struct session *session, long number)
{
    return session->screen.clearings >= number;
}

bool session_clearing(struct session *session, long number)
{
    return session_until(session, has_clearings, number, PLENTY);
}

static bool has_stops(const struct session *session, long number)
{
    return session->stopped && session->stops >= number;
}

bool session_stopped(struct session *session, int stops)
{
    return session_until(session, has_stops, stops, PLENTY);
}

static bool has_ended(const struct session *session, long number)
{
    (void)number;
    return session->ended && session->error_output == -1;
}

bool session_ended(struct session *session)
{
    bool good = session_until(session, has_ended, 0, PLENTY);

    /* What was written before the end is still there. */
    struct pollfd file = { session->terminal, POLLIN, 0 };
    while (session->terminal != -1 && !session->deaf && poll(&file, 1, 0) > 0 && (file.revents & POLLIN) != 0
           && take_output(session))
        ;
    return good;
}

void session_type(struct session *session, const char *bytes, size_t size)
{
    long long end = milliseconds_now() + PLENTY;

    must(fcntl(session->terminal, F_SETFL, O_RDWR | O_NONBLOCK) != -1, "fcntl");
    while (size > 0 && milliseconds_now() < end) {
        ssize_t count = write(session->terminal, bytes, size);
        if (count > 0) {
            bytes += count;
            size -= (size_t)count;
        } else { /* the queue for input is full */
            listen_once(session, 10);
        }
    }
    must(fcntl(session->terminal, F_SETFL, O_RDWR) != -1, "fcntl");
    CHECK(size == 0);
}

void session_keys(struct session *session, const char *keys)
{
    session_type(session, keys, strlen(keys));
}

void session_window(struct session *session, int columns, int rows)
{
    struct winsize size = { .ws_col = (unsigned short)columns, .ws_row = (unsigned short)rows };

    must(ioctl(session->terminal, TIOCSWINSZ, &size) == 0, "window size");
    screen_resize(&session->screen, columns, rows);
}

void session_signal(struct session *session, int signal_number)
{
    must(kill(session->program, signal_number) == 0, "kill");
}

void session_continue(struct session *session, bool foreground)
{
    session->stopped = false;
    must(write(session->commands, foreground ? "f" : "b", 1) == 1, "command");
}

void session_hang_up(struct session *session)
{
    close(session->other_end);
    close(session->terminal);
    session->terminal = session->other_end = -1;
}

void session_check_modes(struct session *session)
{
    struct termios modes = { 0 }; /* not every system fills all of it */

    must(tcgetattr(session->other_end, &modes) == 0, "tcgetattr");
    CHECK_NUMBER(modes.c_iflag, session->modes.c_iflag);
    CHECK_NUMBER(modes.c_oflag, session->modes.c_oflag);
    CHECK_NUMBER(modes.c_cflag, session->modes.c_cflag);
    CHECK_NUMBER(modes.c_lflag, session->modes.c_lflag);
    CHECK(memcmp(modes.c_cc, session->modes.c_cc, sizeof modes.c_cc) == 0);
    CHECK(!session->flags_changed);
}

void session_check_restored(struct session *session)
{
    static const char end[] = "\033[?25h\033[?1049l";

    session_check_modes(session);
    CHECK(!session->screen.other);
    CHECK(session->screen.cursor_visible);
    CHECK(session->screen.wraps);
    CHECK(!session->screen.marks_pastes);
    CHECK(!session->screen.bold && session->screen.colour[0] == '\0');
    /* A terminal without a second screen still shows what the program has left. */
    int left = 0;
    for (int row = 0; row < session->screen.rows; ++row)
        for (int column = 0; column < session->screen.columns; ++column)
            left += strcmp(screen_at(&session->screen, column, row)->text, " ") != 0;
    CHECK_NUMBER(left, 0);
    CHECK(session->screen.row == 0 && session->screen.column == 0);
    CHECK(session->last_size >= sizeof end - 1
          && strcmp(session->last + session->last_size - (sizeof end - 1), end) == 0);
}

void session_finish(struct session *session)
{
    int status;

    CHECK_NUMBER(session->screen.faults, 0);
    CHECK_TEXT(session->screen.first_fault, "");
    if (!session->ended && session->program != 0)
        (void)kill(session->program, SIGKILL);
    if (session->commands != -1)
        close(session->commands);
    (void)waitpid(session->shell, &status, 0);
    if (session->events != -1)
        close(session->events);
    if (session->error_output != -1)
        close(session->error_output);
    if (session->terminal != -1)
        close(session->terminal);
    if (session->other_end != -1)
        close(session->other_end);
    screen_free(&session->screen);
}
