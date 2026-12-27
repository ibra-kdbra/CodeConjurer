#include "interrupt.h"

#include <csignal>

namespace ai2048 {

std::atomic<bool> interrupted{false};
static_assert(std::atomic<bool>::is_always_lock_free && std::atomic<int>::is_always_lock_free,
              "a signal handler may only use such variables");

namespace {

std::atomic<int> last_signal{SIGINT};
std::atomic<void (*)()> repair{nullptr};
static_assert(std::atomic<void (*)()>::is_always_lock_free, "a signal handler may only use such variables");

extern "C" void on_interrupt(int signal)
{
    std::signal(signal, on_interrupt); // some systems go back to the usual effect after one signal
    if (!interrupted.exchange(true)) {
        last_signal = signal;
        return;
    }
    if (void (*const function)() = repair)
        function();
    std::signal(signal, SIG_DFL);
    std::raise(signal);
}

} // namespace

void watch_interrupts()
{
    interrupted = false;
    std::signal(SIGINT, on_interrupt);
    std::signal(SIGTERM, on_interrupt);
#ifdef SIGHUP
    std::signal(SIGHUP, on_interrupt);
#endif
#ifdef SIGQUIT
    std::signal(SIGQUIT, on_interrupt);
#endif
}

void before_sudden_end(void (*function)())
{
    repair = function;
}

int interrupted_status()
{
    return 128 + last_signal;
}

} // namespace ai2048
