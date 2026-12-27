#include "signals.hpp"

#include "filelock/failure.hpp"

#include <sys/signalfd.h>

#include <cerrno>
#include <vector>

namespace filelock::app {

namespace {

/// Not only the usual ones: SIGXCPU comes from a limit on processor time, and SIGUSR1 from people who are used to dd.
/// Whichever it is, an unfinished file and a silent terminal must not stay behind.
std::vector<int> endingSignals()
{
    std::vector<int> numbers{SIGINT,  SIGTERM, SIGHUP,    SIGQUIT, SIGUSR1, SIGUSR2,
                             SIGALRM, SIGXCPU, SIGVTALRM, SIGPROF, SIGIO,   SIGPWR};
#ifdef SIGSTKFLT // never sent by the system, and missing on some processors
    numbers.push_back(SIGSTKFLT);
#endif
    for (int number = SIGRTMIN; number <= SIGRTMAX; ++number)
        numbers.push_back(number);
    return numbers;
}

} // namespace

SignalGate::SignalGate()
{
    sigemptyset(&blocked_);
    for (const int number : endingSignals()) {
        struct sigaction current{};
        // A signal that our parent told us to ignore, as nohup does, stays ignored.
        if (::sigaction(number, nullptr, &current) == 0 && current.sa_handler != SIG_IGN)
            sigaddset(&blocked_, number);
    }
    descriptor_ = UniqueFd(::signalfd(-1, &blocked_, SFD_NONBLOCK | SFD_CLOEXEC));
    if (!descriptor_)
        throwSystem("cannot prepare for signals", errno);
    ::sigprocmask(SIG_BLOCK, &blocked_, nullptr);
}

void SignalGate::deliver() { ::sigprocmask(SIG_UNBLOCK, &blocked_, nullptr); }

SignalGate::Open::Open(const SignalGate& gate) : gate_(gate)
{
    ::sigprocmask(SIG_UNBLOCK, &gate_.blocked_, nullptr);
}

SignalGate::Open::~Open() { ::sigprocmask(SIG_BLOCK, &gate_.blocked_, nullptr); }

} // namespace filelock::app
