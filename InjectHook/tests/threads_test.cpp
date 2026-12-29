// Hooks while other threads run.
#include <hook/hook.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "../src/system.hpp"
#include "support.hpp"

#if defined(__linux__)
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#endif

using hook::Code;
using hook::Hook;

namespace {

#if defined(WITH_SANITIZER)
constexpr int cycles = 2000;
#else
constexpr int cycles = 10000;
#endif

// Several short instructions, so that a thread is often between the ones that are overwritten.
Bytes slow_doubling() { return nops(4) + load_argument(0) + Bytes{0x01, 0xc0} + nops(3) + Bytes{0xc3}; }
int minus_one(int) { return -1; }

// Threads that do the same thing again and again until the end of the test. The short pauses let
// the test finish soon if there are more threads than processors.
class Workers {
public:
    template <typename Function>
    Workers(int count, Function function) {
        for (int i = 0; i < count; ++i) {
            threads_.emplace_back([this, function, i] {
                ++running_;
                while (!stop_.load(std::memory_order_relaxed)) {
                    for (int j = 0; j < 100; ++j) {
                        function(i);
                    }
                    std::this_thread::sleep_for(std::chrono::microseconds(10));
                }
            });
        }
        while (running_.load() < count) {
            std::this_thread::yield();
        }
    }
    ~Workers() { stop(); }

    void stop() {
        stop_ = true;
        for (std::thread& thread : threads_) {
            if (thread.joinable()) {
                thread.join();
            }
        }
    }

private:
    std::atomic<bool> stop_{false};
    std::atomic<int> running_{0};
    std::vector<std::thread> threads_;
};

bool runs_with_wine() {
#if defined(_WIN32)
    return GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version") != nullptr;
#else
    return false;
#endif
}

// Waits until the thread got some time from a processor.
void wait_until_it_runs([[maybe_unused]] std::thread& thread) {
#if defined(__linux__)
    clockid_t clock = 0;
    ASSERT_EQ(pthread_getcpuclockid(thread.native_handle(), &clock), 0);
    timespec begin = {};
    timespec now = {};
    clock_gettime(clock, &begin);
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        clock_gettime(clock, &now);
    } while ((now.tv_sec - begin.tv_sec) * 1000000000LL + now.tv_nsec - begin.tv_nsec < 3000000);
#else
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
#endif
}

}  // namespace

TEST(Threads, SeeOnlyTheOldOrTheNewFunction) {
    // The first five bytes are in one aligned word of eight bytes, or in two.
    for (const std::size_t offset : {0U, 6U}) {
        const Memory function(slow_doubling(), offset);
        Hook<int(int)> hook;
        std::atomic<long> wrong{0};
        std::atomic<long> old_results{0};
        std::atomic<long> new_results{0};
        Workers callers(3, [&](int i) {
            const int argument = i + 1;
            const int result = function.function(offset)(argument);
            old_results += result == 2 * argument ? 1 : 0;
            new_results += result == -1 ? 1 : 0;
            wrong += result != -1 && result != 2 * argument ? 1 : 0;
        });
        for (int i = 0; i < cycles / 8; ++i) {
            ASSERT_TRUE(succeeded(hook.install(function.function(offset), &minus_one)));
            ASSERT_EQ(function.function(offset)(1), -1);
            ASSERT_TRUE(succeeded(hook.disable()));
            ASSERT_EQ(function.function(offset)(1), 2);
            ASSERT_TRUE(succeeded(hook.enable()));
            ASSERT_EQ(function.function(offset)(1), -1);
            ASSERT_TRUE(succeeded(hook.remove()));
            ASSERT_EQ(function.function(offset)(1), 2);
        }
        callers.stop();
        EXPECT_EQ(wrong, 0);
        EXPECT_GT(old_results, 0);
        EXPECT_GT(new_results, 0);
    }
}

namespace {

Hook<int(int)> shared_hook;
int through_original(int value) { return shared_hook.original(value) + 1; }

}  // namespace

TEST(Threads, CanCallTheOriginalDuringAllChanges) {
    const Memory function(slow_doubling());
    std::atomic<long> wrong{0};
    Workers callers(3, [&](int i) {
        const int result = function.function()(i);
        wrong += result != 2 * i && result != 2 * i + 1 ? 1 : 0;
    });
    for (int i = 0; i < cycles / 4; ++i) {
        ASSERT_TRUE(succeeded(shared_hook.install(function.function(), &through_original)));
        ASSERT_EQ(function.function()(5), 11);
        ASSERT_TRUE(succeeded(shared_hook.disable()));
        ASSERT_TRUE(succeeded(shared_hook.enable()));
        ASSERT_TRUE(succeeded(shared_hook.remove()));
    }
    callers.stop();
    EXPECT_EQ(wrong, 0);
}

TEST(Threads, CanHookDifferentFunctions) {
    constexpr int number = 4;
    Bytes code;
    for (int i = 0; i < number; ++i) {
        code = code + slow_doubling();
    }
    const std::size_t distance = code.size() / number;
    const Memory memory(code);
    std::atomic<long> wrong{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < number; ++i) {
        threads.emplace_back([&, i] {
            int(*const function)(int) = memory.function(static_cast<std::size_t>(i) * distance);
            for (int j = 0; j < cycles / 20; ++j) {
                Hook<int(int)> hook;
                wrong += hook.install(function, &minus_one) ? 1 : 0;
                wrong += function(3) != -1 ? 1 : 0;
                wrong += hook.original(3) != 6 ? 1 : 0;
                wrong += hook.remove() ? 1 : 0;
                wrong += function(3) != 6 ? 1 : 0;
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    EXPECT_EQ(wrong, 0);
    EXPECT_EQ(hook::count(), 0U);
}

TEST(Threads, CanHookTheSameFunction) {
    const Memory function(slow_doubling());
    const Snapshot before(function.data());
    std::atomic<long> wrong{0};
    std::atomic<long> successes{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) {
        threads.emplace_back([&] {
            for (int j = 0; j < cycles / 20; ++j) {
                Hook<int(int)> hook;
                const hook::Error error = hook.install(function.function(), &minus_one);
                if (error) {
                    wrong += error.code() != Code::already_hooked ? 1 : 0;
                } else {
                    ++successes;
                    wrong += function.function()(3) != -1 ? 1 : 0;
                }
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    EXPECT_EQ(wrong, 0);
    EXPECT_GT(successes, 0);
    EXPECT_TRUE(before.same());
}

TEST(Threads, CanUseTheSameObject) {
    const Memory function(slow_doubling());
    const Snapshot before(function.data());
    Hook<int(int)> hook;
    ASSERT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
    std::atomic<long> wrong{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) {
        threads.emplace_back([&, i] {
            for (int j = 0; j < cycles / 20; ++j) {
                wrong += ((i + j) % 2 == 0 ? hook.enable() : hook.disable()) ? 1 : 0;
                const int result = function.function()(3);
                wrong += result != -1 && result != 6 ? 1 : 0;
                wrong += hook.original(3) != 6 ? 1 : 0;
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    EXPECT_EQ(wrong, 0);
    ASSERT_TRUE(succeeded(hook.remove()));
    EXPECT_TRUE(before.same());
}

TEST(Threads, CanUseTheHeapAndStartAndEnd) {
    // A stopped thread can hold the lock of the heap, and new threads appear at any time.
    const Memory function(slow_doubling());
    std::atomic<long> wrong{0};
    Workers heap(2, [&](int i) {
        std::vector<std::unique_ptr<char[]>> blocks;
        for (std::size_t j = 0; j < 20; ++j) {
            blocks.emplace_back(new char[(j * 97 + 1) * 13]);
        }
        const int result = function.function()(i);
        wrong += result != -1 && result != 2 * i ? 1 : 0;
    });
    // Wine 9.0 sometimes gives a wrong handle to a thread that creates another one while both are being
    // suspended, also in programs that use only functions of the system.
    Workers starters(runs_with_wine() ? 0 : 2, [&](int i) {
        std::thread([&] {
            const int result = function.function()(i);
            wrong += result != -1 && result != 2 * i ? 1 : 0;
        }).join();
    });
    for (int i = 0; i < cycles / 50; ++i) {
        Hook<int(int)> hook;
        ASSERT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
        ASSERT_EQ(function.function()(1), -1);
    }
    heap.stop();
    starters.stop();
    EXPECT_EQ(wrong, 0);
}

TEST(Threads, ThatWaitDoNotDisturb) {
    std::mutex mutex;
    std::condition_variable condition;
    bool done = false;
    std::vector<std::thread> threads;
    for (int i = 0; i < 100; ++i) {
        threads.emplace_back([&] {
            std::unique_lock<std::mutex> lock(mutex);
            condition.wait(lock, [&] { return done; });
        });
    }
    const Memory function(slow_doubling());
    Hook<int(int)> hook;
    for (int i = 0; i < 50; ++i) {
        ASSERT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
        ASSERT_EQ(function.function()(1), -1);
        ASSERT_TRUE(succeeded(hook.remove()));
    }
    {
        const std::lock_guard<std::mutex> lock(mutex);
        done = true;
    }
    condition.notify_all();
    for (std::thread& thread : threads) {
        thread.join();
    }
}

TEST(Threads, PositionsAreTheOnesOfTheProgram) {
    // All threads execute one instruction, a jump to itself. There are more threads than processors, so
    // some of them are stopped late.
    Memory function(Bytes{0xeb, 0xfe, 0xc3});
    std::vector<std::thread> threads(3 * std::max(2U, std::thread::hardware_concurrency()));
    for (std::thread& thread : threads) {
        thread = std::thread([&] { function.function<void()>()(); });
    }
    for (std::thread& thread : threads) {
        wait_until_it_runs(thread);
    }
    const auto place = reinterpret_cast<std::uintptr_t>(function.data());
    hook::detail::prepare_system();
    const auto begin = std::chrono::steady_clock::now();
    int wrong = 0;
    do {
        // Nothing may be allocated while the threads are stopped.
        std::size_t found = 0;
        bool stopped = false;
        {
            hook::detail::OtherThreads others;
            stopped = others.stop();
            for (std::size_t i = 0; i < others.count(); ++i) {
                found += others.position(i) == place ? 1U : 0U;
            }
        }
        wrong += stopped && found == threads.size() ? 0 : 1;
    } while (std::chrono::steady_clock::now() - begin < std::chrono::milliseconds(1500));
    EXPECT_EQ(wrong, 0);
    function.protect(Protection::everything);
    function.data()[1] = 0;  // the jump leads to the next instruction
    for (std::thread& thread : threads) {
        thread.join();
    }
}

TEST(Threads, InsideTheOverwrittenBytesAreAnError) {
    // The function begins with a nop and a jump to itself that is taken as long as ecx is 0: a thread
    // stays between the first and the last overwritten byte. The code in front of it sets a flag, and
    // ecx to 0.
    std::atomic<int> begun{0};
    const Bytes to_eax = sizeof(void*) == 8 ? Bytes{0x48, 0xb8} : Bytes{0xb8};
    const Bytes before_function = to_eax + little_endian(reinterpret_cast<std::uintptr_t>(&begun), sizeof(void*)) +
                                  Bytes{0xc7, 0x00, 1, 0, 0, 0, 0x31, 0xc9};
    const std::size_t begin = before_function.size();
    Memory function(before_function + Bytes{0x90, 0xe3, 0xfe, 0x90, 0x90, 0x90, 0xb8, 5, 0, 0, 0, 0xc3});
    begun = 0;
    int result = 0;
    std::thread thread([&] { result = function.function<int()>()(); });
    while (begun == 0) {
        std::this_thread::yield();
    }
    wait_until_it_runs(thread);
    const Snapshot before(function.data() + begin);
    hook::Options options;
    options.original = false;
    Hook<int()> hook;
    const hook::Error error = hook.install(function.function<int()>(begin), +[]() { return -1; }, options);
    EXPECT_TRUE(has_code(error, Code::threads_not_stopped));
    EXPECT_TRUE(before.same());
    EXPECT_FALSE(hook.installed());
    function.protect(Protection::everything);
    function.data()[begin + 2] = 0;  // the jump leads to the next instruction
    thread.join();
    EXPECT_EQ(result, 5);
}

TEST(Threads, CanReturnIntoTheFunction) {
    static std::atomic<int> go{0};
    static std::atomic<int> inside{0};
    struct Waiting {
        static int wait(int value) {
            ++inside;
            while (go.load() == 0) {
                std::this_thread::yield();
            }
            return value * 3;
        }
    };
    go = 0;
    inside = 0;
    // The function calls another one that waits, and adds 1. The thread returns to it after it was
    // hooked, unhooked and hooked again.
#if defined(_WIN32) && !defined(_WIN64)
    const Bytes code = Bytes{0x8b, 0x44, 0x24, 0x04, 0x50, 0xb8} + little_endian(reinterpret_cast<std::uintptr_t>(&Waiting::wait), 4) +
                       Bytes{0xff, 0xd0, 0x83, 0xc4, 0x04, 0x40, 0xc3};
#elif defined(_WIN32)
    const Bytes code = Bytes{0x48, 0x83, 0xec, 0x28, 0x48, 0xb8} + little_endian(reinterpret_cast<std::uintptr_t>(&Waiting::wait), 8) +
                       Bytes{0xff, 0xd0, 0x48, 0x83, 0xc4, 0x28, 0xff, 0xc0, 0xc3};
#else
    const Bytes code = Bytes{0x48, 0x83, 0xec, 0x08, 0x48, 0xb8} + little_endian(reinterpret_cast<std::uintptr_t>(&Waiting::wait), 8) +
                       Bytes{0xff, 0xd0, 0x48, 0x83, 0xc4, 0x08, 0xff, 0xc0, 0xc3};
#endif
    const Memory function(code);
    int result = 0;
    std::thread thread([&] { result = function.function()(7); });
    while (inside == 0) {
        std::this_thread::yield();
    }
    Hook<int(int)> hook;
    ASSERT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
    ASSERT_TRUE(succeeded(hook.remove()));
    ASSERT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
    go = 1;
    thread.join();
    EXPECT_EQ(result, 22);
    EXPECT_EQ(hook.original(7), 22);
}

namespace {

hook::CallCounter calls;
std::atomic<int> state{0};

int counted(int) {
    const hook::CallCounter::Call call(calls);
    state = 1;
    while (state != 2) {
        std::this_thread::yield();
    }
    return -1;
}

}  // namespace

TEST(CallCounter, WaitsForCallsThatAreActive) {
    const Memory function(slow_doubling());
    Hook<int(int)> hook;
    ASSERT_TRUE(succeeded(hook.install(function.function(), &counted)));
    state = 0;
    std::thread caller([&] { EXPECT_EQ(function.function()(1), -1); });
    while (state != 1) {
        std::this_thread::yield();
    }
    EXPECT_EQ(calls.active(), 1);
    ASSERT_TRUE(succeeded(hook.remove()));
    EXPECT_FALSE(calls.wait_until_unused(std::chrono::milliseconds(20)));
    state = 2;
    caller.join();
#if !defined(WITH_THREAD_SANITIZER)  // its own thread is always in the code of the program
    EXPECT_TRUE(calls.wait_until_unused(std::chrono::seconds(10)));
#endif
    EXPECT_EQ(calls.active(), 0);
}

#if defined(__linux__)

TEST(Signals, ThreadsThatBlockAllSignalsAreAccepted) {
    std::atomic<int> ready{0};
    int fds[2] = {};
    ASSERT_EQ(pipe(fds), 0);
    std::thread sleeping([&] {
        sigset_t all;
        sigfillset(&all);
        pthread_sigmask(SIG_SETMASK, &all, nullptr);
        ++ready;
        char byte = 0;
        EXPECT_EQ(read(fds[0], &byte, 1), 1);
    });
    std::thread waiting([&] {
        sigset_t all;
        sigfillset(&all);
        pthread_sigmask(SIG_SETMASK, &all, nullptr);
        ++ready;
        siginfo_t info = {};
        while (sigwaitinfo(&all, &info) != SIGUSR1) {
            ADD_FAILURE() << "got another signal: " << info.si_signo;
        }
    });
    while (ready < 2) {
        std::this_thread::yield();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const Memory function(slow_doubling());
    for (int i = 0; i < 20; ++i) {
        Hook<int(int)> hook;
        ASSERT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
        ASSERT_EQ(function.function()(1), -1);
    }
    pthread_kill(waiting.native_handle(), SIGUSR1);
    EXPECT_EQ(write(fds[1], "x", 1), 1);
    sleeping.join();
    waiting.join();
    close(fds[0]);
    close(fds[1]);
}

TEST(Signals, ReadingContinuesButPausesCanBeShorter) {
    std::atomic<int> interrupted{0};
    int fds[2] = {};
    ASSERT_EQ(pipe(fds), 0);
    std::atomic<int> ready{0};
    std::thread reader([&] {
        char byte = 0;
        ++ready;
        EXPECT_EQ(read(fds[0], &byte, 1), 1);
    });
    std::thread sleeper([&] {
        const timespec time = {60, 0};
        ++ready;
        interrupted = nanosleep(&time, nullptr) == -1 && errno == EINTR ? 1 : 0;
    });
    while (ready < 2) {
        std::this_thread::yield();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const Memory function(slow_doubling());
    Hook<int(int)> hook;
    ASSERT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
    sleeper.join();
    EXPECT_EQ(interrupted, 1);
    EXPECT_EQ(write(fds[1], "x", 1), 1);
    reader.join();
    close(fds[0]);
    close(fds[1]);
}

TEST(Signals, AThreadCanSpinForALockOfAStoppedThread) {
    // If the owner of the lock is stopped, the other thread, which blocks the signal, spins until the
    // owner may go on. So the library has to let all threads run for a moment and to try again.
    std::atomic<bool> locked{false};
    std::atomic<bool> done{false};
    const auto use_lock = [&](int work) {
        while (locked.exchange(true)) {
        }
        for (volatile int i = 0; i < work; i = i + 1) {
        }
        locked = false;
    };
    std::thread owner([&] {
        while (!done) {
            use_lock(2000);
            for (volatile int i = 0; i < 20000; i = i + 1) {
            }
        }
    });
    std::thread other([&] {
        sigset_t all;
        sigfillset(&all);
        pthread_sigmask(SIG_SETMASK, &all, nullptr);
        while (!done) {
            use_lock(1);
            std::this_thread::sleep_for(std::chrono::microseconds(1));
        }
    });
    const Memory function(slow_doubling());
    for (int i = 0; i < 30 && !HasFailure(); ++i) {
        Hook<int(int)> hook;
        EXPECT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
        EXPECT_TRUE(succeeded(hook.remove()));
    }
    done = true;
    owner.join();
    other.join();
}

TEST(Signals, AThreadThatBlocksThemAndRunsIsAnError) {
    std::atomic<bool> ready{false};
    std::atomic<bool> stop{false};
    std::thread busy([&] {
        sigset_t all;
        sigfillset(&all);
        pthread_sigmask(SIG_SETMASK, &all, nullptr);
        ready = true;
        while (!stop.load(std::memory_order_relaxed)) {
        }
    });
    while (!ready) {
        std::this_thread::yield();
    }
    const Memory function(slow_doubling());
    const Snapshot before(function.data());
    Hook<int(int)> hook;
    EXPECT_TRUE(has_code(hook.install(function.function(), &minus_one), Code::threads_not_stopped));
    EXPECT_TRUE(before.same());
    stop = true;
    busy.join();
    ASSERT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
}

TEST(Signals, TheHandlersOfTheProgramStay) {
    // One real-time signal is used for a moment; it must be one that has no handler.
    static std::atomic<int> received{0};
    struct sigaction action = {};
    action.sa_handler = [](int) { ++received; };
    struct sigaction old = {};
    ASSERT_EQ(sigaction(SIGRTMAX, &action, &old), 0);
    const Memory function(slow_doubling());
    {
        Workers callers(2, [&](int i) { function.function()(i); });
        for (int i = 0; i < 20; ++i) {
            Hook<int(int)> hook;
            ASSERT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
            raise(SIGRTMAX);
        }
    }
    EXPECT_EQ(received, 20);
    struct sigaction now = {};
    ASSERT_EQ(sigaction(SIGRTMAX, &old, &now), 0);
    EXPECT_EQ(now.sa_handler, action.sa_handler);
    for (int signal = SIGRTMIN; signal < SIGRTMAX; ++signal) {
        ASSERT_EQ(sigaction(signal, nullptr, &now), 0);
        EXPECT_EQ(now.sa_handler, SIG_DFL) << signal;
    }
}

#if !defined(WITH_THREAD_SANITIZER)
TEST(Fork, TheChildHasItsOwnHooks) {
    const Memory function(slow_doubling());
    Hook<int(int)> hook;
    ASSERT_TRUE(succeeded(hook.install(function.function(), &minus_one)));
    const pid_t child = fork();
    if (child == 0) {
        bool good = function.function()(2) == -1 && hook.original(2) == 4;
        good = good && !hook.remove() && function.function()(2) == 4;
        good = good && !hook.install(function.function(), &minus_one) && function.function()(2) == -1;
        _exit(good && !hook.remove() ? 0 : 1);
    }
    int status = -1;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    EXPECT_EQ(status, 0);
    EXPECT_EQ(function.function()(2), -1);
    ASSERT_TRUE(succeeded(hook.remove()));
    EXPECT_EQ(function.function()(2), 4);
}
#endif

#endif
