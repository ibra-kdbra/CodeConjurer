// Ctrl-C and similar signals arrive only at places where the program can clean up.
#pragma once

#include <csignal>

struct pollfd;

namespace cgen {

// Thrown when a signal asks the program to end.
struct Interrupted {
    int signal;
};

// Holds back SIGINT, SIGTERM, SIGHUP and SIGQUIT from now on. Signals that are ignored already,
// as under nohup, stay ignored. A write to a closed pipe or beyond the limit for the size of
// a file gives an error instead of a signal.
void hold_signals();

// Throws Interrupted if one of the signals has arrived.
void check_signals();

// Like poll without a time limit, but throws Interrupted if a signal arrives.
void wait_for(pollfd* descriptors, unsigned long count);

// In a child process before exec: the signals work as they did when the program was started.
void restore_signals_in_child();

// Ends the program by this signal, so that a shell sees the usual status (130 for Ctrl-C).
[[noreturn]] void end_by_signal(int signal);

}  // namespace cgen
