// The one exception type that carries an expected failure, with a reason the caller can act on.
#pragma once

#include <stdexcept>
#include <string>

namespace filelock {

enum class Reason {
    System,       // input/output, memory or operating system
    Usage,        // the request itself makes no sense
    WrongKey,     // wrong password, or a header that was changed; the two cannot be told apart
    Damaged,      // changed, cut off or inconsistent data
    Unsupported,  // not this format, a newer one, or beyond the accepted limits
    TooLarge,     // more content than the caller accepts
    BadName,      // a file name from the network that is not safe to use
    Exists,       // the output is already there
    Network,      // the connection failed or ended too early
    TimedOut,     // the other side did not answer in time
    PeerReported, // the other side says that it failed
    Interrupted,  // a signal asked the program to stop
};

class Failure : public std::runtime_error {
public:
    Failure(Reason reason, const std::string& message) : std::runtime_error(message), reason_(reason) {}
    Reason reason() const noexcept { return reason_; }

private:
    Reason reason_;
};

/// The system's text for a value of errno.
std::string errorText(int error);

/// Throws Failure(Reason::System) with `what` followed by the text for `error` (a value of errno).
[[noreturn]] void throwSystem(const std::string& what, int error);

} // namespace filelock
