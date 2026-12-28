#include "child.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

extern char** environ;

namespace app {
namespace {

extern "C" void do_nothing(int) {}

// The variables of this program with two changes.
std::vector<std::string> environment_for(const Child& child) {
    std::vector<std::string> variables;
    for (char** variable = environ; *variable; ++variable) {
        const std::string text = *variable;
        if (text.compare(0, 4, "PWD=") != 0 && text.compare(0, 11, "LESSSECURE=") != 0) variables.push_back(text);
    }
    variables.push_back("PWD=" + child.path);
    if (child.look_only) variables.push_back("LESSSECURE=1");
    return variables;
}

std::vector<char*> pointers_to(std::vector<std::string>& texts) {
    std::vector<char*> pointers;
    for (std::string& text : texts) pointers.push_back(text.data());
    pointers.push_back(nullptr);
    return pointers;
}

}  // namespace

std::string run_child(const Child& child, const std::function<bool()>& give_up) {
    // Prepared before fork(): afterwards the new process must not allocate memory, because other threads exist.
    std::vector<std::string> arguments = child.arguments;
    std::vector<std::string> environment = environment_for(child);
    const std::vector<char*> argument_pointers = pointers_to(arguments);
    const std::vector<char*> environment_pointers = pointers_to(environment);
    int report[2];
    if (pipe2(report, O_CLOEXEC) != 0) return std::strerror(errno);

    // Signals are only let in while waiting, so none can slip through between a check and the waiting.
    sigset_t every;
    sigset_t before;
    sigfillset(&every);
    struct sigaction noticed{};
    struct sigaction usual_child{};
    struct sigaction usual_quit{};
    noticed.sa_handler = do_nothing;
    sigemptyset(&noticed.sa_mask);
    sigaction(SIGCHLD, &noticed, &usual_child);
    sigaction(SIGQUIT, &noticed, &usual_quit);  // Ctrl-\ is meant for the other program, like Ctrl-C
    pthread_sigmask(SIG_SETMASK, &every, &before);

    const pid_t process = fork();
    if (process == 0) {
        signal(SIGPIPE, SIG_DFL);
        signal(SIGCHLD, SIG_DFL);
        pthread_sigmask(SIG_SETMASK, &before, nullptr);
        if (fchdir(child.directory) == 0) execvpe(argument_pointers[0], argument_pointers.data(), environment_pointers.data());
        const int error = errno;
        [[maybe_unused]] const ssize_t written = write(report[1], &error, sizeof error);
        _exit(127);
    }
    int error = process < 0 ? errno : 0;
    close(report[1]);
    if (process > 0 && read(report[0], &error, sizeof error) != sizeof error) error = 0;
    close(report[0]);

    while (process > 0) {
        int status = 0;
        const pid_t changed = waitpid(process, &status, WNOHANG | WUNTRACED);
        if (changed < 0 || (changed == process && !WIFSTOPPED(status))) break;
        if (changed == process) {
            // The user has stopped it with Ctrl-Z and expects the shell. "fg" continues both.
            raise(SIGSTOP);
            kill(process, SIGCONT);
            continue;
        }
        if (give_up()) break;
        ppoll(nullptr, 0, nullptr, &before);
    }

    // A shell that was killed may have left the terminal to a group of processes that does not exist any more.
    signal(SIGTTOU, SIG_IGN);
    tcsetpgrp(STDIN_FILENO, getpgrp());
    signal(SIGTTOU, SIG_DFL);
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
    sigaction(SIGCHLD, &usual_child, nullptr);
    sigaction(SIGQUIT, &usual_quit, nullptr);
    return error == 0 ? std::string() : std::strerror(error);
}

}  // namespace app
