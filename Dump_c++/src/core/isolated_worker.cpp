#include "isolated_worker.h"

#if defined(__unix__) || defined(__APPLE__)

#include <sys/resource.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>

namespace abidump {
namespace {

constexpr int finished = 0, stopped_one_task = 1, out_of_budget = 2;
constexpr std::uint64_t tick_milliseconds = 10;

/// Everything that the signal handlers of the worker need. Only the worker process uses it.
struct WorkerState {
    int pipe = -1;
    char buffer[1 << 16];
    volatile std::size_t complete = 0;  // bytes of `buffer` that belong to complete results
    volatile std::size_t task = 0;
    volatile bool sending = false;      // the results of earlier tasks are on their way and must arrive as a whole
    std::size_t task_of_last_tick = 0;
    std::uint64_t ticks_of_task = 0, ticks = 0, max_ticks_of_task = 0, max_ticks = 0;
    std::uint64_t memory_limit = 0;
};
WorkerState worker;

std::uint64_t memory_in_use() {
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
#if defined(__APPLE__)
    return static_cast<std::uint64_t>(usage.ru_maxrss);
#else
    return static_cast<std::uint64_t>(usage.ru_maxrss) * 1024;
#endif
}

void send(const char* data, std::size_t size) {
    while (size > 0) {
        const ssize_t written = write(worker.pipe, data, size);
        if (written < 0) {
            if (errno == EINTR) continue;
            _exit(out_of_budget);  // nobody listens any more
        }
        data += written;
        size -= static_cast<std::size_t>(written);
    }
}

/// Delivers what is complete and ends the process. Uses only functions that are allowed in a signal handler.
[[noreturn]] void give_up(int status) {
    worker.sending = true;
    send(worker.buffer, worker.complete);
    _exit(status);
}

void on_crash(int) { give_up(stopped_one_task); }

void on_tick(int) {
    if (worker.task != worker.task_of_last_tick) {
        worker.task_of_last_tick = worker.task;
        worker.ticks_of_task = 0;
    }
    ++worker.ticks;
    if (worker.sending) return;
    if (worker.ticks > worker.max_ticks) give_up(out_of_budget);
    if (++worker.ticks_of_task > worker.max_ticks_of_task || memory_in_use() > worker.memory_limit) give_up(stopped_one_task);
}

void install_handlers() {
    // A stack that is full leaves no room for a handler, so the handlers get a stack of their own.
    static char handler_stack[1 << 16];
    stack_t stack{};
    stack.ss_sp = handler_stack;
    stack.ss_size = sizeof handler_stack;
    sigaltstack(&stack, nullptr);
    struct sigaction action {};
    action.sa_flags = SA_ONSTACK | SA_RESTART;
    sigfillset(&action.sa_mask);
    action.sa_handler = on_crash;
    for (const int number : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) sigaction(number, &action, nullptr);
    action.sa_handler = on_tick;
    sigaction(SIGPROF, &action, nullptr);
    action.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &action, nullptr);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
}

[[noreturn]] void work(int pipe, std::size_t first, std::size_t count, const std::function<std::string(std::size_t)>& task,
                       const WorkLimits& limits, std::uint64_t milliseconds_left, std::uint64_t output_left) {
    worker.pipe = pipe;
    worker.task = first;
    worker.task_of_last_tick = first;
    worker.max_ticks_of_task = limits.task_milliseconds / tick_milliseconds;
    worker.max_ticks = milliseconds_left / tick_milliseconds;
    worker.memory_limit = memory_in_use() + limits.memory;
    install_handlers();
    const rlimit no_core_file{0, 0};
    setrlimit(RLIMIT_CORE, &no_core_file);
    itimerval timer{};
    timer.it_interval.tv_usec = timer.it_value.tv_usec = static_cast<suseconds_t>(tick_milliseconds * 1000);
    setitimer(ITIMER_PROF, &timer, nullptr);

    for (std::size_t i = first; i < count; ++i) {
        worker.task = i;
        std::string result;
        try {
            result = task(i);
        } catch (...) {
            give_up(stopped_one_task);
        }
        if (result.size() > output_left) give_up(out_of_budget);
        output_left -= result.size();
        // Each result is its length in 8 bytes and its text. Only parent and child of one program read this.
        const std::uint64_t length = result.size();
        if (worker.complete + sizeof length + result.size() > sizeof worker.buffer) {
            worker.sending = true;
            send(worker.buffer, worker.complete);
            worker.complete = 0;
            worker.sending = false;
        }
        if (sizeof length + result.size() > sizeof worker.buffer) {
            worker.sending = true;
            send(reinterpret_cast<const char*>(&length), sizeof length);
            send(result.data(), result.size());
            worker.sending = false;
            continue;
        }
        const std::size_t at = worker.complete;
        std::memcpy(worker.buffer + at, &length, sizeof length);
        std::memcpy(worker.buffer + at + sizeof length, result.data(), result.size());
        worker.complete = at + sizeof length + result.size();
    }
    give_up(finished);
}

/// Processor time of all worker processes that have ended.
std::uint64_t milliseconds_of_children() {
    rusage usage{};
    getrusage(RUSAGE_CHILDREN, &usage);
    const auto milliseconds = [](const timeval& time) {
        return static_cast<std::uint64_t>(time.tv_sec) * 1000 + static_cast<std::uint64_t>(time.tv_usec) / 1000;
    };
    return milliseconds(usage.ru_utime) + milliseconds(usage.ru_stime);
}

/// Reads until the other side closes the pipe.
std::string read_all(int pipe) {
    std::string all;
    char block[1 << 16];
    for (;;) {
        const ssize_t size = read(pipe, block, sizeof block);
        if (size < 0 && errno == EINTR) continue;
        if (size <= 0) return all;
        all.append(block, static_cast<std::size_t>(size));
    }
}

}  // namespace

std::optional<std::vector<std::optional<std::string>>> run_isolated(std::size_t count,
                                                                    const std::function<std::string(std::size_t)>& task,
                                                                    const WorkLimits& limits) {
    std::vector<std::optional<std::string>> results(count);
    std::size_t next = 0, failures = 0;
    std::uint64_t output_left = limits.total_output;
    const std::uint64_t start = milliseconds_of_children();
    const std::uint64_t budget = limits.total_milliseconds + count / 20;
    while (next < count) {
        const std::uint64_t used = milliseconds_of_children() - start;
        if (used >= budget) break;
        int ends[2];
        if (pipe(ends) != 0) {
            if (next == 0) return std::nullopt;
            break;
        }
        const pid_t child = fork();
        if (child < 0) {
            close(ends[0]);
            close(ends[1]);
            if (next == 0) return std::nullopt;
            break;
        }
        if (child == 0) {
            close(ends[0]);
            work(ends[1], next, count, task, limits, budget - used, output_left);
        }
        close(ends[1]);
        const std::string received = read_all(ends[0]);
        close(ends[0]);
        int status = 0;
        while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}

        std::size_t at = 0;
        std::uint64_t length = 0;
        while (next < count && received.size() - at >= sizeof length) {
            std::memcpy(&length, received.data() + at, sizeof length);
            if (length > received.size() - at - sizeof length) break;
            results[next++] = received.substr(at + sizeof length, static_cast<std::size_t>(length));
            at += sizeof length + static_cast<std::size_t>(length);
            output_left -= length < output_left ? length : output_left;
        }
        if (WIFEXITED(status) && WEXITSTATUS(status) == out_of_budget) break;
        if (next < count) ++next;  // the task that ended the worker has no result
        if (++failures > limits.failures) break;
    }
    return results;
}

}  // namespace abidump

#else  // no fork()

namespace abidump {

std::optional<std::vector<std::optional<std::string>>> run_isolated(std::size_t, const std::function<std::string(std::size_t)>&,
                                                                    const WorkLimits&) {
    return std::nullopt;
}

}  // namespace abidump

#endif
