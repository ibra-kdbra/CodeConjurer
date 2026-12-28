#include "display_check.hpp"

#if defined(__unix__) || defined(__APPLE__)
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <SFML/Window.hpp>
#include <cerrno>
#endif

namespace verlet::viewer {

#if defined(__unix__) || defined(__APPLE__)

namespace {

/// Reads one byte; 0 if the other side has gone.
char read_byte(int file) {
    char byte = 0;
    ssize_t length = 0;
    do {
        length = read(file, &byte, 1);
    } while (length < 0 && errno == EINTR);
    return length == 1 ? byte : 0;
}

[[noreturn]] void try_display(int report, int release) {
    // Whatever SFML has to say would only repeat the message of the caller.
    const int nowhere = open("/dev/null", O_WRONLY);
    if (nowhere >= 0) dup2(nowhere, STDERR_FILENO);
    const bool has_screen = sf::VideoMode::getDesktopMode().width > 0;
    const sf::Context context;
    const char result = has_screen && sf::Context::getActiveContextId() != 0 ? 'y' : 'n';
    if (write(report, &result, 1) == 1) read_byte(release);
    _exit(0);
}

}  // namespace

DisplayCheck::DisplayCheck() {
    int report[2];
    int release[2];
    if (pipe(report) != 0) return;  // cannot test, so let the real attempt decide
    if (pipe(release) != 0) {
        close(report[0]);
        close(report[1]);
        return;
    }
    child_ = fork();
    if (child_ == 0) {
        close(report[0]);
        close(release[1]);
        try_display(report[1], release[0]);
    }
    close(report[1]);
    close(release[0]);
    if (child_ > 0) works_ = read_byte(report[0]) == 'y';  // nothing arrives if SFML has ended the child
    close(report[0]);
    release_ = release[1];
}

DisplayCheck::~DisplayCheck() {
    if (release_ >= 0) close(release_);
    if (child_ > 0) {
        while (waitpid(child_, nullptr, 0) < 0 && errno == EINTR) {
        }
    }
}

#else

DisplayCheck::DisplayCheck() = default;
DisplayCheck::~DisplayCheck() = default;

#endif

}  // namespace verlet::viewer
