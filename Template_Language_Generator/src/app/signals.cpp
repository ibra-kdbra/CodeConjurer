#include "app/signals.hpp"

#include <poll.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "core/errors.hpp"

namespace cgen {

namespace {

constexpr int ending_signals[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT};
constexpr int error_signals[] = {SIGPIPE, SIGXFSZ};

sigset_t held_signals;
sigset_t original_mask;
struct sigaction original_actions[2];
volatile std::sig_atomic_t arrived_signal = 0;

void remember_signal(int signal) { arrived_signal = signal; }

}  // namespace

void hold_signals() {
    sigemptyset(&held_signals);
    for (const int signal : ending_signals) {
        struct sigaction action {};
        sigaction(signal, nullptr, &action);
        if (action.sa_handler != SIG_IGN) {
            sigaddset(&held_signals, signal);
        }
    }
    sigprocmask(SIG_BLOCK, &held_signals, &original_mask);

    for (const int signal : ending_signals) {
        if (sigismember(&held_signals, signal) == 1) {
            struct sigaction action {};
            action.sa_handler = remember_signal;
            sigemptyset(&action.sa_mask);
            sigaction(signal, &action, nullptr);
        }
    }
    for (int i = 0; i < 2; ++i) {
        struct sigaction action {};
        action.sa_handler = SIG_IGN;
        sigemptyset(&action.sa_mask);
        sigaction(error_signals[i], &action, &original_actions[i]);
    }
}

void check_signals() {
    if (arrived_signal != 0) {
        throw Interrupted{arrived_signal};
    }
    const timespec no_time{0, 0};
    const int signal = sigtimedwait(&held_signals, nullptr, &no_time);
    if (signal > 0) {
        throw Interrupted{signal};
    }
}

void wait_for(pollfd* descriptors, unsigned long count) {
    sigset_t mask = original_mask;
    for (const int signal : ending_signals) {
        if (sigismember(&held_signals, signal) == 1) {
            sigdelset(&mask, signal);
        }
    }
    while (ppoll(descriptors, count, nullptr, &mask) < 0) {
        if (errno != EINTR) {
            throw Failure(std::string("cannot wait for input: ") + std::strerror(errno));
        }
        check_signals();
    }
}

void restore_signals_in_child() {
    for (const int signal : ending_signals) {
        if (sigismember(&held_signals, signal) == 1) {
            struct sigaction action {};
            action.sa_handler = SIG_DFL;
            sigemptyset(&action.sa_mask);
            sigaction(signal, &action, nullptr);
        }
    }
    for (int i = 0; i < 2; ++i) {
        sigaction(error_signals[i], &original_actions[i], nullptr);
    }
    sigprocmask(SIG_SETMASK, &original_mask, nullptr);
}

void end_by_signal(int signal) {
    struct sigaction action {};
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    sigaction(signal, &action, nullptr);
    raise(signal);
    sigset_t only_this;
    sigemptyset(&only_this);
    sigaddset(&only_this, signal);
    sigprocmask(SIG_UNBLOCK, &only_this, nullptr);
    _exit(128 + signal);  // not reached
}

}  // namespace cgen
