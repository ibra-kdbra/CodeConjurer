#include "session.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { PATIENCE = 10000 /* milliseconds */ };

/* What the shell reports about the program. */
typedef struct {
    char kind; /* 's' stopped, 'e' ended */
    int status;
} Report;

static long now(void)
{
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return time.tv_sec * 1000 + time.tv_nsec / 1000000;
}

/* ---- the screen ---- */

static char (*active(Emulator *screen))[SCREEN_COLUMNS_MAX + 1]
{
    return screen->alternate ? screen->second : screen->normal;
}

static void blank(Emulator *screen)
{
    char (*lines)[SCREEN_COLUMNS_MAX + 1] = active(screen);
    for (int y = 0; y < SCREEN_ROWS_MAX; y++) {
        memset(lines[y], ' ', SCREEN_COLUMNS_MAX);
        lines[y][SCREEN_COLUMNS_MAX] = '\0';
    }
}

static void line_feed(Emulator *screen)
{
    if (screen->y + 1 < screen->rows) {
        screen->y++;
        return;
    }
    char (*lines)[SCREEN_COLUMNS_MAX + 1] = active(screen);
    memmove(lines[0], lines[1], (size_t)(screen->rows - 1) * sizeof lines[0]);
    memset(lines[screen->rows - 1], ' ', SCREEN_COLUMNS_MAX);
}

static void run_sequence(Emulator *screen)
{
    const char *text = screen->sequence + 2; /* after ESC [ */
    int first = 0, second = 0;
    const char end = screen->sequence[screen->sequence_length - 1];
    if (strcmp(text, "?1049h") == 0) {
        if (screen->alternate) {
            screen->strange++; /* the place of the cursor on the normal screen would be lost */
            fprintf(stderr, "the second screen is there already\n");
        }
        screen->saved_x = screen->x;
        screen->saved_y = screen->y;
        screen->alternate = true;
        blank(screen);
    } else if (strcmp(text, "?1049l") == 0) {
        screen->alternate = false;
        screen->x = screen->saved_x;
        screen->y = screen->saved_y;
    } else if (strcmp(text, "?25l") == 0 || strcmp(text, "?25h") == 0) {
        screen->cursor = end == 'h';
    } else if (strcmp(text, "2J") == 0) {
        blank(screen);
    } else if (end == 'H' && sscanf(text, "%d;%dH", &first, &second) == 2 && first >= 1 && first <= screen->rows
               && second >= 1 && second <= screen->columns) {
        screen->y = first - 1;
        screen->x = second - 1;
    } else if (end == 'm') {
        screen->coloured = screen->coloured || strcmp(text, "0m") != 0;
    } else {
        screen->strange++;
        fprintf(stderr, "strange sequence: %s\n", text);
    }
}

static void take_byte(Emulator *screen, char byte)
{
    if (screen->sequence_length > 0) {
        screen->sequence[screen->sequence_length++] = byte;
        screen->sequence[screen->sequence_length] = '\0';
        const bool ends = screen->sequence_length > 2 && byte >= 0x40 && byte <= 0x7E;
        if (ends)
            run_sequence(screen);
        if (ends || screen->sequence_length + 1 >= sizeof screen->sequence)
            screen->sequence_length = 0;
        return;
    }
    switch (byte) {
    case '\033':
        screen->sequence[0] = byte;
        screen->sequence_length = 1;
        break;
    case '\n':
        line_feed(screen);
        break;
    case '\r':
        screen->x = 0;
        break;
    default:
        if (screen->x < screen->columns)
            active(screen)[screen->y][screen->x++] = byte;
        else
            screen->strange++; /* nothing may be written past the edge */
    }
}

const char *session_screen(const Session *session)
{
    static char text[SCREEN_ROWS_MAX * (SCREEN_COLUMNS_MAX + 1) + 1];
    const Emulator *screen = &session->screen;
    char *end = text;
    for (int y = 0; y < screen->rows; y++) {
        const char *line = screen->alternate ? screen->second[y] : screen->normal[y];
        int length = screen->columns;
        while (length > 0 && line[length - 1] == ' ')
            length--;
        memcpy(end, line, (size_t)length);
        end += length;
        *end++ = '\n';
    }
    *end = '\0';
    return text;
}

/* ---- the shell between the test and the program ---- */

static void say(int terminal, const char *text)
{
    if (write(terminal, text, strlen(text)) < 0) {
        /* the terminal may have gone */
    }
}

static void shell(const char *const *arguments, const char *const *environment, int orders, int reports)
{
    static const int unwanted[] = {SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU, SIGHUP, SIGPIPE};
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);
    for (size_t i = 0; i < sizeof unwanted / sizeof unwanted[0]; i++)
        signal(unwanted[i], SIG_IGN);
    say(STDOUT_FILENO, "$ before the game\r\n");

    const pid_t program = fork();
    if (program == 0) {
        setpgid(0, 0);
        tcsetpgrp(STDIN_FILENO, getpid());
        for (size_t i = 0; i < sizeof unwanted / sizeof unwanted[0]; i++)
            signal(unwanted[i], SIG_DFL);
        close(orders);
        close(reports);
        execve(arguments[0], (char *const *)arguments, (char *const *)environment);
        perror(arguments[0]);
        _exit(127);
    }
    setpgid(program, program);
    if (write(reports, &program, sizeof program) != (ssize_t)sizeof program)
        _exit(1);
    for (;;) {
        int status = 0;
        if (waitpid(program, &status, WUNTRACED) < 0)
            _exit(1);
        tcsetpgrp(STDIN_FILENO, getpid());
        const Report report = {WIFSTOPPED(status) ? 's' : 'e', status};
        if (report.kind == 's')
            say(STDOUT_FILENO, "$ stopped\r\n");
        if (write(reports, &report, sizeof report) != (ssize_t)sizeof report || report.kind == 'e')
            _exit(0);
        char order;
        if (read(orders, &order, 1) != 1) {
            kill(program, SIGKILL);
            _exit(1);
        }
        say(STDOUT_FILENO, "$ fg\r\n");
        tcsetpgrp(STDIN_FILENO, program);
        kill(-program, SIGCONT);
    }
}

bool session_start(Session *session, const char *const *arguments, const char *const *environment, int columns,
                   int rows)
{
    memset(session, 0, sizeof *session);
    session->screen.columns = columns;
    session->screen.rows = rows;
    session->screen.cursor = true;
    blank(&session->screen);

    int orders[2], reports[2];
    session->terminal = posix_openpt(O_RDWR | O_NOCTTY);
    if (session->terminal < 0 || grantpt(session->terminal) != 0 || unlockpt(session->terminal) != 0
        || pipe(orders) != 0 || pipe(reports) != 0)
        return false;
    const char *name = ptsname(session->terminal);
    session->line = name != NULL ? open(name, O_RDWR | O_NOCTTY) : -1;
    if (session->line < 0)
        return false;
    const struct winsize size = {(unsigned short)rows, (unsigned short)columns, 0, 0};
    ioctl(session->terminal, TIOCSWINSZ, &size);
    tcgetattr(session->line, &session->before);

    fflush(stdout);
    fflush(stderr);
    session->shell = fork();
    if (session->shell == 0) {
        setsid();
        const int terminal = open(name, O_RDWR); /* becomes the controlling terminal */
#ifdef TIOCSCTTY
        ioctl(terminal, TIOCSCTTY, 0);
#endif
        dup2(terminal, STDIN_FILENO);
        dup2(terminal, STDOUT_FILENO);
        dup2(terminal, STDERR_FILENO);
        if (terminal > STDERR_FILENO)
            close(terminal);
        close(session->terminal);
        close(session->line);
        close(orders[1]);
        close(reports[0]);
        shell(arguments, environment, orders[0], reports[1]);
    }
    close(orders[0]);
    close(reports[1]);
    session->orders = orders[1];
    session->reports = reports[0];
    return session->shell > 0
           && read(session->reports, &session->program, sizeof session->program) == (ssize_t)sizeof session->program;
}

/* ---- the side of the test ---- */

void session_send_bytes(Session *session, const char *bytes, size_t count)
{
    while (count > 0) {
        const ssize_t sent = write(session->terminal, bytes, count);
        if (sent <= 0)
            return;
        bytes += sent;
        count -= (size_t)sent;
    }
}

void session_send(Session *session, const char *keys)
{
    session_send_bytes(session, keys, strlen(keys));
}

/* Reads once, waiting at most so long. */
static bool listen_once(Session *session, long milliseconds)
{
    struct pollfd terminal = {session->terminal, POLLIN, 0};
    if (session->terminal < 0 || poll(&terminal, 1, milliseconds > 0 ? (int)milliseconds : 0) <= 0)
        return false;
    char bytes[4096];
    const ssize_t count = read(session->terminal, bytes, sizeof bytes);
    for (ssize_t i = 0; i < count; i++)
        take_byte(&session->screen, bytes[i]);
    if (count > 0)
        session->written += count;
    return count > 0;
}

static bool wait_for(Session *session, const char *text, bool present)
{
    const long limit = now() + PATIENCE;
    for (;;) {
        if ((strstr(session_screen(session), text) != NULL) == present && session->screen.sequence_length == 0)
            return true;
        const long rest = limit - now();
        if (rest <= 0) {
            printf("--- waited in vain for \"%s\" %s\n%s---\n", text, present ? "to appear" : "to vanish",
                   session_screen(session));
            return false;
        }
        listen_once(session, rest < 50 ? rest : 50);
    }
}

bool session_wait_for(Session *session, const char *text)
{
    return wait_for(session, text, true);
}

bool session_wait_without(Session *session, const char *text)
{
    return wait_for(session, text, false);
}

void session_listen(Session *session, int milliseconds)
{
    const long limit = now() + milliseconds;
    while (now() < limit)
        listen_once(session, limit - now());
}

void session_resize(Session *session, int columns, int rows)
{
    const struct winsize size = {(unsigned short)rows, (unsigned short)columns, 0, 0};
    session->screen.columns = columns;
    session->screen.rows = rows;
    ioctl(session->terminal, TIOCSWINSZ, &size); /* sends SIGWINCH to the program */
}

/* Waits for a report and reads the terminal meanwhile, so that the program is never blocked. */
static bool next_report(Session *session, Report *report)
{
    const long limit = now() + PATIENCE;
    while (now() < limit) {
        struct pollfd reports = {session->reports, POLLIN, 0};
        if (poll(&reports, 1, 0) > 0) {
            const bool good = read(session->reports, report, sizeof *report) == (ssize_t)sizeof *report;
            while (listen_once(session, 0)) {
            }
            return good;
        }
        if (!listen_once(session, 20) && session->terminal < 0) {
            const struct timespec pause = {0, 5000000};
            nanosleep(&pause, NULL);
        }
    }
    return false;
}

bool session_wait_stopped(Session *session)
{
    Report report;
    return next_report(session, &report) && report.kind == 's';
}

void session_foreground(Session *session)
{
    if (write(session->orders, "f", 1) != 1)
        perror("orders");
}

int session_wait_end(Session *session)
{
    Report report;
    if (!next_report(session, &report) || report.kind != 'e')
        return -1;
    return WIFEXITED(report.status) ? WEXITSTATUS(report.status) : 128 + WTERMSIG(report.status);
}

bool session_settings_restored(const Session *session)
{
    struct termios after;
    if (tcgetattr(session->line, &after) != 0)
        return false;
    return after.c_iflag == session->before.c_iflag && after.c_oflag == session->before.c_oflag
           && after.c_cflag == session->before.c_cflag && after.c_lflag == session->before.c_lflag
           && memcmp(after.c_cc, session->before.c_cc, sizeof after.c_cc) == 0;
}

void session_hang_up(Session *session)
{
    close(session->terminal);
    close(session->line);
    session->terminal = session->line = -1;
}

void session_close(Session *session)
{
    if (session->terminal >= 0)
        session_hang_up(session);
    close(session->orders); /* ends a shell that is still waiting */
    close(session->reports);
    int status;
    const long limit = now() + PATIENCE;
    while (waitpid(session->shell, &status, WNOHANG) == 0) {
        if (now() > limit) {
            kill(session->program, SIGKILL);
            kill(session->shell, SIGKILL);
        }
        const struct timespec pause = {0, 5000000};
        nanosleep(&pause, NULL);
    }
}
