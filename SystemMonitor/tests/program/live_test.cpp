// Tests with the running system. Their limits are generous, because other programs run at the same time.
#include <gtest/gtest.h>
#include <malloc.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <fstream>
#include <functional>
#include <sstream>

#include "model/sampler.hpp"
#include "proc/reader.hpp"
#include "proc/signals.hpp"
#include "screen/monitor.hpp"
#include "support/fake_system.hpp"
#include "support/pty_program.hpp"
#include "term/painter.hpp"

// These tools keep freed memory for a while, so the size of the process says nothing. GCC and Clang name them differently.
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define MONITOR_TESTS_WITH_SANITIZER
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
#define MONITOR_TESTS_WITH_SANITIZER
#endif
#endif

namespace {

// A child process that says when it is ready and runs until it is destroyed.
class Child {
public:
    explicit Child(const std::function<void()>& prepare, const std::function<void()>& work = [] { pause(); }) {
        int ready[2];
        if (pipe(ready) != 0) abort();
        pid_ = fork();
        if (pid_ == 0) {
            prctl(PR_SET_PDEATHSIG, SIGKILL);
            prepare();
            if (::write(ready[1], "x", 1) != 1) _exit(1);
            for (;;) work();
        }
        char byte;
        if (::read(ready[0], &byte, 1) != 1) abort();
        close(ready[0]);
        close(ready[1]);
    }
    ~Child() {
        kill(pid_, SIGKILL);
        waitpid(pid_, nullptr, 0);
    }
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    pid_t pid() const { return pid_; }
    double cpu_seconds() const {
        clockid_t clock;
        timespec time{};
        if (clock_getcpuclockid(pid_, &clock) != 0 || clock_gettime(clock, &time) != 0) return -1;
        return static_cast<double>(time.tv_sec) + static_cast<double>(time.tv_nsec) / 1e9;
    }

private:
    pid_t pid_ = -1;
};

class Live : public ::testing::Test {
protected:
    model::Snapshot next() { return sampler_.next(reader_.read()); }
    static const model::Process* find(const model::Snapshot& snapshot, pid_t pid) {
        for (const auto& process : snapshot.processes) {
            if (process.identity.number == static_cast<std::uint64_t>(pid)) return &process;
        }
        return nullptr;
    }

    proc::Reader reader_{proc::Places{}};
    model::Sampler sampler_{model::SamplerSettings{static_cast<std::uint64_t>(sysconf(_SC_CLK_TCK)), false}};
};

TEST_F(Live, ABusyProcessAndASleepingOne) {
    const Child busy([] {}, [] { for (volatile int i = 0; i < 1000000; i = i + 1) {} });
    const Child idle([] {});
    std::string problem;
    for (int attempt = 0; attempt < 3; ++attempt) {
        next();
        const double before = busy.cpu_seconds();
        const auto begin = std::chrono::steady_clock::now();
        usleep(1000000);
        const model::Snapshot snapshot = next();
        const double real = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        // On a computer with much else to do the process does not get a whole core. The clock of the kernel tells how
        // much it really got.
        const double got = 100 * (busy.cpu_seconds() - before) / real;
        const double shown = find(snapshot, busy.pid())->cpu_percent.value();
        const double shown_idle = find(snapshot, idle.pid())->cpu_percent.value();
        problem.clear();
        if (shown > 110) problem = "more than one core";
        if (got > 60 && shown < 50) problem = "too little";
        if (shown < got - 15 || shown > got + 15) problem = "not what the kernel says";
        if (shown_idle >= 5) problem = "the sleeping process";
        problem += problem.empty() ? "" : ": " + std::to_string(shown) + " instead of " + std::to_string(got);
        if (problem.empty()) break;
    }
    EXPECT_EQ(problem, "");
}

TEST_F(Live, OnlyUsedMemoryCounts) {
    constexpr std::size_t mebibyte = 1024 * 1024;
    const auto resident = [&](pid_t pid) { return find(next(), pid)->resident.value(); };
    const Child plain([] {});
    const Child large([] {
        void* memory = mmap(nullptr, 1024 * mebibyte, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (memory == MAP_FAILED) _exit(1);
        for (std::size_t at = 0; at < 20 * mebibyte; at += 1024) static_cast<volatile char*>(memory)[at] = 1;
    });
    // Compared with the same process without the memory: the tools that look for errors make every process larger.
    const auto difference = static_cast<double>(resident(large.pid())) - static_cast<double>(resident(plain.pid()));
    EXPECT_GE(difference, 19.0 * mebibyte);
    EXPECT_LE(difference, 40.0 * mebibyte);
}

TEST_F(Live, AnUnusualName) {
    const Child child([] { prctl(PR_SET_NAME, "a (b) c"); });
    const model::Snapshot snapshot = next();
    const model::Process* process = find(snapshot, child.pid());
    ASSERT_TRUE(process);
    EXPECT_EQ(process->name, "a (b) c");
    EXPECT_EQ(process->parent, static_cast<std::uint64_t>(getpid()));
    EXPECT_EQ(process->user_number, geteuid());
    ASSERT_TRUE(process->age_seconds);
    EXPECT_LT(*process->age_seconds, 5);
}

TEST_F(Live, ProcessesThatEndWhileTheyAreRead) {
    const Child maker([] {}, [] {
        pid_t children[4];
        for (pid_t& child : children) {
            if ((child = fork()) == 0) _exit(0);
        }
        for (const pid_t child : children) waitpid(child, nullptr, 0);
    });
    for (int picture = 0; picture < 100; ++picture) {
        const model::Snapshot snapshot = next();
        ASSERT_FALSE(snapshot.processes.empty());
        for (const auto& process : snapshot.processes) ASSERT_TRUE(process.state) << process.identity.number;
    }
}

TEST_F(Live, NumbersAgreeRoughlyWithPs) {
    test::ProgramSetup ps;
    ps.arguments = {"/bin/ps", "-e", "-o", "stat="};
    const auto result = test::run(ps);
    if (result.status != 0) GTEST_SKIP() << "ps is not installed";
    const model::Snapshot snapshot = next();
    std::istringstream lines(result.out);
    int total = 0;
    int running = 0;
    for (std::string line; std::getline(lines, line);) {
        ++total;
        if (line[0] == 'R') ++running;
    }
    EXPECT_NEAR(static_cast<double>(snapshot.processes.size()), total, 10 + total / 5.0);
    EXPECT_NEAR(static_cast<double>(snapshot.running), running, 12);
}

TEST_F(Live, SignalsReachOnlyTheSameProcess) {
    const Child child([] {});
    const model::Snapshot snapshot = next();
    const model::Identity identity = find(snapshot, child.pid())->identity;
    EXPECT_EQ(proc::send_signal(identity.number, identity.start + 1, SIGKILL), std::errc::no_such_process);
    EXPECT_EQ(waitpid(child.pid(), nullptr, WNOHANG), 0) << "still running";
    EXPECT_FALSE(proc::send_signal(identity.number, identity.start, SIGTERM));
    int status = 0;
    EXPECT_EQ(waitpid(child.pid(), &status, 0), child.pid());
    EXPECT_EQ(WTERMSIG(status), SIGTERM);
    EXPECT_EQ(proc::send_signal(identity.number, identity.start, SIGTERM), std::errc::no_such_process);
    EXPECT_EQ(proc::send_signal(0, 0, SIGTERM), std::errc::no_such_process);
}

TEST_F(Live, TheProgramSendsASignalAfterAQuestion) {
    const Child child([] { prctl(PR_SET_NAME, "victim-of-test"); });
    test::ProgramSetup setup;
    // The child has the command line of this test program, so the filter chooses it by its number of the user and name.
    setup.arguments = {MONITOR_PROGRAM, "-d", "0.2", "-f", "program_tests", "-s", "-age"};
    setup.environment = {{"TERM", "xterm"}, {"LC_ALL", "C.UTF-8"}};
    test::PtyProgram program(setup);
    ASSERT_TRUE(program.wait_for_text(std::to_string(child.pid())));
    program.send("\x1b[B");
    const std::string question = std::to_string(child.pid()) + " of ";
    // Other processes may match as well, so the right line is searched.
    bool found = false;
    for (int line = 0; line < 12 && !found; ++line) {
        program.send("x");
        ASSERT_TRUE(program.wait_for_text("[N]o"));
        found = program.screen().shows(question);
        if (!found) {
            program.send("n\x1b[B");
            ASSERT_TRUE(program.wait_for([](const auto& screen) { return !screen.shows("[N]o"); }));
        }
    }
    ASSERT_TRUE(found) << program.screen().all();
    program.send("y");
    EXPECT_TRUE(program.wait_for_text("TERM was sent to " + std::to_string(child.pid())));
    int status = 0;
    EXPECT_EQ(waitpid(child.pid(), &status, 0), child.pid());
    EXPECT_EQ(WTERMSIG(status), SIGTERM);
}

TEST_F(Live, ASignalToTheMonitorItselfLeavesNoDisorder) {
    test::ProgramSetup setup;
    // Only the monitor itself has this text in its command line, also if the tests run several times at once.
    setup.arguments = {MONITOR_PROGRAM, "-f", "only-the-monitor-of-" + std::to_string(getpid())};
    setup.environment = {{"TERM", "xterm"}, {"LC_ALL", "C.UTF-8"}};
    test::PtyProgram program(setup);
    ASSERT_TRUE(program.wait_for_text("1 of "));
    program.send("\x1b[B");
    program.send("x");
    ASSERT_TRUE(program.wait_for_text(std::to_string(program.pid()) + " of ")) << program.screen().all();
    program.send("k");
    EXPECT_EQ(program.wait_for_end(), 0);
    EXPECT_TRUE(program.settings_are_restored());
    EXPECT_FALSE(program.screen().alternative_screen());
}

TEST(Endurance, TenThousandPicturesUseNothingUp) {
    test::FakeSystem system;
    test::add_three_processes(system);
    proc::Reader reader(system.places());
    model::Sampler sampler({});
    screen::Monitor monitor({});
    term::Painter painter(term::ColorDepth::basic);
    const auto resident_pages = [] {
        std::ifstream file("/proc/self/statm");
        long total = 0;
        long resident = 0;
        file >> total >> resident;
        return resident;
    };
    const auto next_handle = [] {
        const int handle = dup(0);
        close(handle);
        return handle;
    };
    [[maybe_unused]] long pages = 0;
    int handle = 0;
    for (int picture = 1; picture <= 10000; ++picture) {
        monitor.update(sampler.next(reader.read()));
        painter.show(monitor.draw());
        if (picture == 1000) {
            pages = resident_pages();
            handle = next_handle();
        }
    }
    EXPECT_EQ(next_handle(), handle);
#if !defined(MONITOR_TESTS_WITH_SANITIZER)
    EXPECT_LT(resident_pages() - pages, 256) << "one mebibyte";
#endif
}

}  // namespace
