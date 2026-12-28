#include "model/background.hpp"

#include <signal.h>

#include <system_error>
#include <thread>

namespace model {

Background Background::threads(std::function<void()> when_done) { return Background(true, std::move(when_done)); }

void Background::run(std::function<void()> work) const {
    if (!uses_threads_) return work();
    auto all = [work = std::move(work), when_done = when_done_] {
        work();
        when_done();
    };
    // Signals are the business of the main thread. A new thread inherits the mask of the one that starts it.
    sigset_t every;
    sigset_t before;
    sigfillset(&every);
    pthread_sigmask(SIG_SETMASK, &every, &before);
    bool started = true;
    try {
        std::thread(all).detach();
    } catch (const std::system_error&) {
        started = false;
    }
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
    if (!started) all();  // without a thread it takes longer, but works
}

}  // namespace model
