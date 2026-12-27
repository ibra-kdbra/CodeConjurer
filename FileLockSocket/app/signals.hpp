// Signals that end a program, as something to look at instead of something that happens.
#pragma once

#include "filelock/files.hpp"

#include <signal.h>

namespace filelock::app {

/// Blocks every signal that somebody can send to end the program, except SIGKILL and those that report a crash, and
/// offers them as an Interrupt. All cleaning up is done by destructors on the normal way out; afterwards deliver() lets
/// the waiting signal end the process, so that the caller sees the usual status.
class SignalGate {
public:
    SignalGate();

    Interrupt interrupt() const { return Interrupt(descriptor_.get()); }
    /// Returns only if no signal is waiting.
    void deliver();

    /// While an object of this class exists, the signals act at once. For waiting in places that cannot be
    /// interrupted, and only while there is nothing to clean up.
    class Open {
    public:
        explicit Open(const SignalGate& gate);
        ~Open();
        Open(const Open&) = delete;
        Open& operator=(const Open&) = delete;

    private:
        const SignalGate& gate_;
    };

private:
    sigset_t blocked_;
    UniqueFd descriptor_;
};

} // namespace filelock::app
