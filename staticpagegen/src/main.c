#include "platform.h"

#include "options.h"
#include "publish.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void on_signal(int number)
{
    (void)number;
    publish_interrupt();
}

static void set_signals(void)
{
    static const int stop[] = {SIGINT, SIGTERM, SIGHUP};
    struct sigaction action, previous;
    size_t i;

    memset(&action, 0, sizeof action);
    sigemptyset(&action.sa_mask);
    action.sa_handler = SIG_IGN;
    /* A closed pipe and the limit for file sizes are errors of the call that meets them, not reasons to die. */
    sigaction(SIGPIPE, &action, NULL);
    sigaction(SIGXFSZ, &action, NULL);
    /* No SA_RESTART: a read that waits has to end. */
    action.sa_handler = on_signal;
    for (i = 0; i < sizeof stop / sizeof stop[0]; i++)
        if (sigaction(stop[i], NULL, &previous) == 0 && previous.sa_handler != SIG_IGN)
            sigaction(stop[i], &action, NULL);
}

/* Without this, the first file that is opened could take the place of standard error and receive the messages. */
static bool fill_standard_files(void)
{
    int fd;

    for (fd = STDIN_FILENO; fd <= STDERR_FILENO; fd++)
        if (fcntl(fd, F_GETFD) < 0 && open("/dev/null", O_RDWR) != fd)
            return false;
    return true;
}

int main(int argc, char **argv)
{
    struct options options;
    int code;

    if (!fill_standard_files()) {
        fprintf(stderr, PROGRAM_NAME ": /dev/null: cannot be opened: %s\n", strerror(errno));
        return 1;
    }
    set_signals();
    options_read(&options, argc, argv);
    switch (options.action) {
    case ACTION_PRINT:
        code = 0;
        if (fputs(options.text.data, stdout) == EOF || fflush(stdout) == EOF) {
            fprintf(stderr, PROGRAM_NAME ": standard output: %s\n", strerror(errno));
            code = 1;
        }
        break;
    case ACTION_REJECT:
        fprintf(stderr, PROGRAM_NAME ": %s\n" PROGRAM_NAME ": try --help\n", options.text.data);
        code = 2;
        break;
    case ACTION_PUBLISH:
    default:
        code = publish(&options.settings, stderr);
        break;
    }
    options_free(&options);
    return code;
}
