// Threads, processes, signals: the traced program must not notice anything.
#include "support/traced.h"

#include <algorithm>
#include <csignal>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

using namespace testing_support;

namespace {

std::size_t count(const std::string& text, const std::string& part) {
    std::size_t found = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) ++found;
    return found;
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

class Processes : public ::testing::Test {
protected:
    void SetUp() override { REQUIRE_TRACING(); }

    void build(const std::string& source, const std::vector<std::string>& flags = {"-g", "-O0", "-pthread"}) {
        workspace.write("test.cpp", source);
        ASSERT_TRUE(compile(workspace, "test.cpp", "program", flags));
    }
    // Traces the program and compares its behaviour with an untraced run.
    RunResult trace(std::vector<std::string> options = {}, const std::string& input = {}) {
        RunSettings settings;
        settings.directory = workspace.path();
        settings.input = input;
        const RunResult alone = run({"./program"}, settings);
        options.push_back("./program");
        const RunResult result = calltrace(workspace, options, settings);
        expectClean(result);
        EXPECT_EQ(result.status, alone.status);
        EXPECT_EQ(result.out, alone.out);
        return result;
    }

    Workspace workspace;
};

TEST_F(Processes, EveryCallOfEightThreadsIsReported) {
    build(R"(
#include <cstdio>
#include <thread>
#include <vector>
#include <atomic>
std::atomic<long> sum{0};
void work(int thread, int number) { sum += thread * 1000 + number; }
void body(int thread) { for (int i = 0; i < 1000; ++i) work(thread, i); }
int main() {
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) threads.emplace_back(body, i);
    for (auto& thread : threads) thread.join();
    std::printf("%ld\n", sum.load());
}
)");
    for (const std::vector<std::string>& options :
         {std::vector<std::string>{"-f", "work"}, std::vector<std::string>{"-r", "-f", "work", "-f", "body"}}) {
        const RunResult result = trace(options);
        std::set<std::pair<int, int>> seen;
        std::map<std::string, std::set<int>> ownerOf;
        std::size_t calls = 0;
        for (const std::string& line : lines(result.err)) {
            char prefix[32] = {};
            int thread = 0;
            int number = 0;
            const std::size_t start = line.find("work(int thread = ");
            if (start == std::string::npos) continue;
            ++calls;
            ASSERT_EQ(std::sscanf(line.c_str(), "[%31[0-9]]", prefix), 1) << line;
            ASSERT_EQ(std::sscanf(line.c_str() + start, "work(int thread = %d, int number = %d)", &thread, &number), 2);
            seen.insert({thread, number});
            ownerOf[prefix].insert(thread);
        }
        EXPECT_EQ(calls, 8000u);
        EXPECT_EQ(seen.size(), 8000u);
        EXPECT_EQ(ownerOf.size(), 8u);
        for (const auto& [id, owners] : ownerOf) EXPECT_EQ(owners.size(), 1u) << id;
    }
}

TEST_F(Processes, HundredsOfThreads) {
    build(R"(
#include <thread>
#include <vector>
void work(int number) {}
int main() {
    for (int round = 0; round < 3; ++round) {
        std::vector<std::thread> threads;
        for (int i = 0; i < 150; ++i) threads.emplace_back(work, i);
        for (auto& thread : threads) thread.join();
    }
}
)");
    const RunResult result = trace({"-r", "-f", "work"});
    EXPECT_EQ(count(result.err, "work(int number = "), 450u);
}

TEST_F(Processes, ChildrenOfForkAreFollowed) {
    build(R"(
#include <cstdio>
#include <sys/wait.h>
#include <unistd.h>
int child(int n) { return n + 1; }
int parent(int n) { return n + 2; }
int main() {
    int sum = 0;
    for (int i = 0; i < 20; ++i) {
        const pid_t pid = fork();
        if (pid == 0) _exit(child(i));
        int status = 0;
        waitpid(pid, &status, 0);
        sum += WIFEXITED(status) ? WEXITSTATUS(status) : 1000;
        parent(i);
    }
    std::printf("%d\n", sum);
}
)");
    const RunResult followed = trace({"-r"});
    EXPECT_EQ(count(followed.err, " child(int n = "), 20u);
    EXPECT_EQ(count(followed.err, " parent(int n = "), 20u);
    // The stack of the parent is also that of the child.
    EXPECT_EQ(count(followed.err, "]   child(int n = "), 20u);

    const RunResult alone = trace({"-r", "--no-follow"});
    EXPECT_EQ(count(alone.err, "child(int n = "), 0u);
    EXPECT_EQ(count(alone.err, "  parent(int n = "), 20u);
    EXPECT_FALSE(contains(alone.err, "["));
}

TEST_F(Processes, ChildrenThatAreNotFollowedContainNoBreakpoints) {
    // The child compares its code with the file.
    build(R"(
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sys/wait.h>
#include <unistd.h>
#include <link.h>
#include <vector>
int helper(int n) { return n; }
int differences() {
    static int found = 0;
    dl_iterate_phdr([](dl_phdr_info* info, size_t, void*) {
        std::ifstream file("/proc/self/exe", std::ios::binary);
        for (int i = 0; i < info->dlpi_phnum; ++i) {
            const auto& part = info->dlpi_phdr[i];
            if (part.p_type != PT_LOAD || !(part.p_flags & PF_X)) continue;
            std::vector<char> bytes(part.p_filesz);
            file.seekg(part.p_offset);
            file.read(bytes.data(), bytes.size());
            const char* memory = reinterpret_cast<const char*>(info->dlpi_addr + part.p_vaddr);
            for (size_t k = 0; k < bytes.size(); ++k) found += bytes[k] != memory[k];
        }
        return 1;
    }, nullptr);
    return found;
}
int main() {
    helper(1);
    const pid_t pid = fork();
    if (pid == 0) {
        std::printf("child %d\n", differences());
        std::fflush(stdout);
        _exit(helper(3));
    }
    int status = 0;
    waitpid(pid, &status, 0);
    std::printf("%d\n", status);
}
)");
    const RunResult result = trace({"-r", "--no-follow"});
    EXPECT_EQ(result.out, "child 0\n768\n");
    EXPECT_TRUE(contains(result.err, "helper(int n = 1)"));
    EXPECT_FALSE(contains(result.err, "helper(int n = 3)"));
}

TEST_F(Processes, SystemVforkAndExec) {
    build(R"(
#include <cstdio>
#include <cstdlib>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
int step(int n) { return n; }
int inVfork(int n) { return n; }
int main(int argc, char** argv) {
    if (argc > 1) return step(std::atoi(argv[1]));
    step(1);
    std::printf("%d\n", std::system("exit 3"));
    step(2);
    const pid_t first = vfork();
    if (first == 0) { inVfork(5); execl("/bin/true", "true", nullptr); _exit(1); }
    int status = 0;
    waitpid(first, &status, 0);
    std::printf("%d\n", status);
    const pid_t second = vfork();
    if (second == 0) _exit(inVfork(6));
    waitpid(second, &status, 0);
    std::printf("%d\n", status);
    char* arguments[] = {argv[0], const_cast<char*>("44"), nullptr};
    pid_t third = 0;
    posix_spawn(&third, "/proc/self/exe", nullptr, nullptr, arguments, environ);
    waitpid(third, &status, 0);
    std::printf("%d\n", WEXITSTATUS(status));
    std::fflush(stdout);
    step(7);
    execl("/bin/sh", "sh", "-c", "echo end; exit 9", nullptr);
}
)");
    const RunResult followed = trace({"-r"});
    EXPECT_EQ(followed.status, 9);
    for (const char* line : {"step(int n = 1)", "step(int n = 2)", "inVfork(int n = 5)", "inVfork(int n = 6)",
                             "main(int argc = 2, char** argv = [\"./program\", \"44\"])", "step(int n = 44)", "step(int n = 7)"})
        EXPECT_EQ(count(followed.err, line), 1u) << line << "\n" << followed.err;

    const RunResult alone = trace({"-r", "--no-follow"});
    EXPECT_EQ(alone.status, 9);
    for (const char* line : {"step(int n = 1)", "step(int n = 2)", "step(int n = 7)"})
        EXPECT_EQ(count(alone.err, line), 1u) << line;
    for (const char* line : {"inVfork", "step(int n = 44)"}) EXPECT_EQ(count(alone.err, line), 0u) << line;
}

TEST_F(Processes, SignalsReachTheProgram) {
    build(R"(
#include <csignal>
#include <cstdio>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
volatile sig_atomic_t usr = 0, alarms = 0, children = 0, traps = 0, continued = 0;
int inHandler(int n) { return n; }
void onUsr(int) { ++usr; inHandler(usr); }
void onAlarm(int) { ++alarms; }
void onChild(int) { ++children; }
void onTrap(int) { ++traps; }
void onContinue(int) { ++continued; }
int busy(int n) { return n + 1; }
int main() {
    std::signal(SIGUSR1, onUsr);
    std::signal(SIGALRM, onAlarm);
    std::signal(SIGCHLD, onChild);
    std::signal(SIGTRAP, onTrap);
    std::signal(SIGCONT, onContinue);
    for (int i = 0; i < 5; ++i) raise(SIGUSR1);
    const itimerval timer{{0, 2000}, {0, 2000}};
    setitimer(ITIMER_REAL, &timer, nullptr);
    int n = 0;
    while (alarms < 20) n = busy(n);
    const itimerval none{};
    setitimer(ITIMER_REAL, &none, nullptr);
    raise(SIGTRAP);
    kill(getpid(), SIGTRAP);
    asm volatile("int3");
    const pid_t child = fork();
    if (child == 0) {
        raise(SIGSTOP);
        _exit(7);
    }
    int status = 0;
    waitpid(child, &status, WUNTRACED);
    const bool stopped = WIFSTOPPED(status) && WSTOPSIG(status) == SIGSTOP;
    kill(child, SIGCONT);
    while (waitpid(child, &status, 0) < 0) {}
    std::printf("%d %d %d %d %d\n", int(usr), int(traps), children > 0, stopped, WEXITSTATUS(status));
}
)");
    const RunResult result = trace({"-r"});
    EXPECT_EQ(result.out, "5 3 1 1 7\n");
    EXPECT_EQ(count(result.err, "inHandler(int n = "), 5u);
    EXPECT_TRUE(contains(result.err, "    inHandler(int n = 5)"));  // within onUsr within main
}

TEST_F(Processes, EndBySignal) {
    build(R"(
#include <csignal>
#include <cstdlib>
#include <cstdio>
#include <unistd.h>
void fail(int how) {
    if (how == 1) std::abort();
    if (how == 2) *reinterpret_cast<volatile int*>(0x10) = 1;
    if (how == 3) kill(getpid(), SIGKILL);
    if (how == 4) raise(SIGTERM);
    if (how == 5) _exit(42);
    if (how == 6) { asm volatile("int3"); }
    if (how == 7) throw how;
}
int main() {
    int how = 0;
    if (std::scanf("%d", &how) == 1) fail(how);
}
)");
    const struct {
        const char* input;
        int status;
        const char* message;
    } cases[] = {
        {"1", 134, "ended by signal 6, SIGABRT (Aborted)\n"},
        {"2", 139, "ended by signal 11, SIGSEGV (Segmentation fault) at address 0x10\n"},
        {"3", 137, "ended by signal 9, SIGKILL (Killed)\n"},
        {"4", 143, "ended by signal 15, SIGTERM (Terminated)\n"},
        {"5", 42, ""},
        {"6", 133, "ended by signal 5, SIGTRAP (Trace/breakpoint trap)\n"},
        {"7", 134, "ended by signal 6, SIGABRT (Aborted)\n"},
    };
    for (const auto& item : cases) {
        const RunResult result = trace({}, item.input);
        EXPECT_EQ(result.status, item.status);
        const std::string expected = std::string("main()   test.cpp:15\n  fail(int how = ") + item.input +
                                     ")   test.cpp:6\n" + item.message;
        const std::string report = result.err.substr(0, result.err.find("terminate called")) +
                                   (contains(result.err, "terminate called") ? item.message : "");
        EXPECT_EQ(report, expected);
    }
}

TEST_F(Processes, TreatmentOfSigtrapStays) {
    build(R"(
#include <csignal>
#include <cstdio>
#include <pthread.h>
#include <sys/syscall.h>
#include <unistd.h>
int handled = 0;
int step(int n) { return n; }
void onTrap(int) { step(1); ++handled; }
void onUser(int) { step(2); }
bool isIgnored() { struct sigaction now; sigaction(SIGTRAP, nullptr, &now); return now.sa_handler == SIG_IGN; }
int main() {
    // Ignored.
    std::signal(SIGTRAP, SIG_IGN);
    step(3);
    raise(SIGTRAP);
    step(4);
    raise(SIGTRAP);
    std::printf("%d\n", isIgnored());
    // Blocked, then taken without a handler.
    std::signal(SIGTRAP, SIG_DFL);
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGTRAP);
    pthread_sigmask(SIG_BLOCK, &set, nullptr);
    step(5);
    raise(SIGTRAP);
    step(6);
    int signal = 0;
    sigwait(&set, &signal);
    std::printf("%d\n", signal);
    pthread_sigmask(SIG_UNBLOCK, &set, nullptr);
    // A handler that calls functions, several times.
    std::signal(SIGTRAP, onTrap);
    for (int i = 0; i < 5; ++i) { raise(SIGTRAP); step(7); }
    std::printf("%d\n", handled);
    // A handler of another signal that blocks everything.
    struct sigaction action {};
    action.sa_handler = onUser;
    sigfillset(&action.sa_mask);
    sigaction(SIGUSR1, &action, nullptr);
    raise(SIGUSR1);
    raise(SIGTRAP);
    std::printf("%d\n", handled);
    // Only once.
    action.sa_handler = onTrap;
    action.sa_flags = SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    sigaction(SIGTRAP, &action, nullptr);
    raise(SIGTRAP);
    struct sigaction now;
    sigaction(SIGTRAP, nullptr, &now);
    std::printf("%d %d\n", handled, now.sa_handler == SIG_DFL);
    std::fflush(stdout);
    step(8);
    raise(SIGTRAP);
}
)");
    for (const std::vector<std::string>& options : {std::vector<std::string>{"-r"}, std::vector<std::string>{"-f", "step"}}) {
        const RunResult result = trace(options);
        EXPECT_EQ(result.status, 133);
        EXPECT_EQ(result.out, "1\n5\n5\n6\n7 1\n");
        EXPECT_EQ(count(result.err, "step(int n = 1)"), 7u);
        EXPECT_EQ(count(result.err, "step(int n = 7)"), 5u);
    }
    EXPECT_TRUE(compile(workspace, "test.cpp", "program", {"-g", "-O0", "-static"}));
    trace();
}

TEST_F(Processes, SignalMasksStay) {
    build(R"(
#include <csignal>
#include <cstdio>
bool isBlocked(int signal) { sigset_t now; sigprocmask(SIG_SETMASK, nullptr, &now); return sigismember(&now, signal); }
int main() {
    sigset_t all;
    sigfillset(&all);
    sigprocmask(SIG_SETMASK, &all, nullptr);
    std::printf("%d %d\n", isBlocked(SIGTRAP), isBlocked(SIGUSR1));
}
)");
    EXPECT_EQ(trace().out, "1 1\n");
}

TEST_F(Processes, ForkInAProgramWithThreads) {
    build(R"(
#include <atomic>
#include <cstdio>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
std::atomic<int> sum{0};
int work(int n) { return n; }
void body(int n) {
    for (int i = 0; i < 20; ++i) {
        const pid_t pid = fork();
        if (pid == 0) _exit(work(3));
        int status = 0;
        waitpid(pid, &status, 0);
        sum += WIFEXITED(status) ? WEXITSTATUS(status) : 1000;
        work(1);
    }
}
int main() {
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) threads.emplace_back(body, i);
    for (auto& thread : threads) thread.join();
    std::printf("%d\n", sum.load());
}
)");
    const RunResult result = trace({"-r"});
    EXPECT_EQ(result.out, "240\n");
    EXPECT_EQ(count(result.err, "work(int n = 3)"), 80u);
    EXPECT_EQ(count(result.err, "work(int n = 1)"), 80u);
    const RunResult alone = trace({"-r", "--no-follow"});
    EXPECT_EQ(count(alone.err, "work(int n = 3)"), 0u);
    EXPECT_EQ(count(alone.err, "work(int n = 1)"), 80u);
}

TEST_F(Processes, FirstThreadEndsBeforeTheOthers) {
    build(R"(
#include <cstdio>
#include <pthread.h>
#include <unistd.h>
int work(int n) { return n; }
void* body(void*) { usleep(50000); for (int i = 0; i < 100; ++i) work(i); std::puts("done"); return nullptr; }
int main() {
    pthread_t thread;
    pthread_create(&thread, nullptr, body, nullptr);
    pthread_exit(nullptr);
}
)");
    const RunResult result = trace({"-r"});
    EXPECT_EQ(count(result.err, "work(int n = "), 100u);
}

TEST_F(Processes, ExecInAThreadEndsTheOthers) {
    build(R"(
#include <thread>
#include <unistd.h>
int work(int n) { return n; }
int main(int argc, char**) {
    if (argc > 1) return work(12);
    std::thread sleeper([] { for (;;) pause(); });
    std::thread starter([] { work(11); execl("/proc/self/exe", "again", "x", nullptr); });
    starter.join();
}
)");
    const RunResult result = trace({"-r"});
    EXPECT_EQ(result.status, 12);
    EXPECT_EQ(count(result.err, "work(int n = 11)"), 1u);
    EXPECT_EQ(count(result.err, "work(int n = 12)"), 1u);
}

TEST_F(Processes, ProgramsThatSwitchTheirStack) {
    build(R"(
#include <cstdio>
#include <ucontext.h>
ucontext_t home, other;
char stack[65536];
int step(int n) { return n; }
void coroutine() { for (int i = 10; i < 13; ++i) { step(i); swapcontext(&other, &home); } }
int main() {
    getcontext(&other);
    other.uc_stack.ss_sp = stack;
    other.uc_stack.ss_size = sizeof stack;
    other.uc_link = &home;
    makecontext(&other, coroutine, 0);
    for (int i = 0; i < 3; ++i) { step(i); swapcontext(&home, &other); }
    std::puts("end");
}
)");
    const RunResult result = trace({"-r"});
    // Every call has its result directly behind it, at the same depth.
    const auto all = lines(result.err);
    for (int n : {0, 1, 2, 10, 11, 12}) {
        const std::string call = "step(int n = " + std::to_string(n) + ")";
        const auto found = std::find_if(all.begin(), all.end(),
                                        [&](const std::string& line) { return contains(line, call); });
        ASSERT_NE(found, all.end()) << call << "\n" << result.err;
        const std::string indent = found->substr(0, found->find('s'));
        EXPECT_EQ(indent, "  ") << result.err;
        EXPECT_EQ(*(found + 1), indent + "= " + std::to_string(n)) << result.err;
    }
}

TEST_F(Processes, FirstInstructionsHaveTheirNormalEffect) {
    // The breakpoint stands on instructions that need the index r12 and that store the flags of the processor.
    build(R"(
#include <cstdio>
__attribute__((naked, noinline)) long third() { asm("mov 8(%rsp,%r12,1),%rax\n ret"); }
__attribute__((naked, noinline)) long flags() { asm("pushfq\n pop %rax\n ret"); }
__attribute__((noinline)) void setFlags(long value) { asm volatile("push %0\n popfq" : : "r"(value) : "cc", "memory"); }
int main() {
    long value;
    asm volatile("push %%r12\n mov $16,%%r12\n push $33\n push $22\n push $11\n call *%1\n add $24,%%rsp\n pop %%r12"
                 : "=a"(value) : "b"(&third) : "memory", "cc", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11");
    const long found = flags();
    std::printf("%ld %ld\n", value, found & 0x100);
    std::fflush(stdout);
    setFlags(found);
    std::puts("end");
}
)", {"-g", "-O1", "-mno-red-zone", "-fcf-protection=none"});
    const RunResult result = trace();
    EXPECT_EQ(result.out, "33 0\nend\n");
    EXPECT_EQ(result.err.find("ended by signal"), std::string::npos) << result.err;
}

TEST_F(Processes, StoppingAndContinuingWithSeveralThreads) {
    // The first instruction of the function (`lea`) and the one behind the call (`cmp`) are executed as copies at another
    // place. A thread that has to stop at this moment must not stay there.
    build(R"(
#include <atomic>
#include <csignal>
#include <cstdio>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
__attribute__((noinline)) int add(int a, int b) { return a + b; }
int main() {
    const pid_t program = getpid();
    const pid_t child = fork();
    if (child == 0) {
        for (int i = 0; i < 400; ++i) {
            kill(program, SIGSTOP);
            usleep(500);
            kill(program, SIGCONT);
            usleep(1500);
        }
        _exit(0);
    }
    std::atomic<bool> isOver{false};
    std::atomic<long> wrong{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&] {
            for (int i = 0; !isOver; ++i)
                if (add(i & 1023, 1) != (i & 1023) + 1) ++wrong;
        });
    int status = 0;
    waitpid(child, &status, 0);
    isOver = true;
    for (auto& thread : threads) thread.join();
    std::printf("%ld %d\n", wrong.load(), status);
}
)", {"-g", "-O2", "-pthread", "-fcf-protection=none"});
    RunSettings settings;
    settings.directory = workspace.path();
    const RunResult result = calltrace(workspace, {"-r", "-f", "add", "-o", "report", "./program"}, settings);
    expectClean(result);
    EXPECT_EQ(result.status, 0) << result.err;
    EXPECT_EQ(result.out, "0 0\n");
}

TEST_F(Processes, LibrariesLoadedAtTheSamePlaceOneAfterTheOther) {
    workspace.write("one.c", "int run(int (*back)(int), int x) { return back(x) + 1; }\n");
    workspace.write("two.c", "int run(int (*back)(int), int x) { return back(x) * 70; }\n");
    for (const char* name : {"one", "two"})
        ASSERT_TRUE(compile(workspace, std::string(name) + ".c", std::string(name) + ".so", {"-O2", "-shared", "-fPIC"}));
    build(R"(
#include <cstdio>
#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>
int back(int x) { return x + 1; }
int use(const char* name, int x) {
    void* library = dlopen(name, RTLD_NOW);
    if (!library) return -1;
    const int result = reinterpret_cast<int (*)(int (*)(int), int)>(dlsym(library, "run"))(back, x);
    dlclose(library);
    return result;
}
int main() {
    for (int i = 0; i < 3; ++i) std::printf("%d %d\n", use("./one.so", i), use("./two.so", i));
    std::fflush(stdout);
    if (fork() == 0) {
        std::printf("%d\n", use("./two.so", 5));
        std::fflush(stdout);
        _exit(0);
    }
    int status = 0;
    wait(&status);
    std::printf("%d\n", status);
}
)", {"-g", "-O0", "-ldl"});
    for (const std::vector<std::string>& more : {std::vector<std::string>{}, {"--no-follow"}, {"--libraries"}, {"--max-calls", "9"}}) {
        std::vector<std::string> options = {"-r", "-f", "main", "-f", "use", "-f", "back"};
        options.insert(options.end(), more.begin(), more.end());
        const RunResult result = trace(options);
        // A return that is not seen would look like a call that was left.
        EXPECT_FALSE(contains(result.err, "left by")) << result.err;
        if (more.empty()) {
            EXPECT_EQ(count(result.err, "back(int x = "), 7u) << result.err;
        }
    }
}

TEST_F(Processes, StandardInputBelongsToTheProgram) {
    build(R"(
#include <cstdio>
void got(int c) {}
int main() { for (int c; (c = std::getchar()) != EOF;) got(c); }
)");
    const RunResult result = trace({}, "ab");
    EXPECT_EQ(count(result.err, "got(int c = 97)"), 1u);
    EXPECT_EQ(count(result.err, "got(int c = 98)"), 1u);
}

const char* const server = R"(
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <unistd.h>
volatile sig_atomic_t stop = 0;
long total = 0;
int tick(int n) { return n + 1; }
void other() { int n = 1000000; while (!stop) { n = tick(n); usleep(200); } }
int main() {
    std::signal(SIGUSR2, [](int) { stop = 1; });
    std::puts("ready");
    std::fflush(stdout);
    std::thread thread(other);
    int n = 0;
    while (!stop) { n = tick(n); usleep(100); }
    thread.join();
    std::printf("still well\n");
    return 21;
}
)";

// Not with run(): that would wait for the traced program, too.
pid_t traceRunning(pid_t process, const char* option, const std::string& report) {
    const std::string number = std::to_string(process);
    const pid_t tracer = fork();
    if (tracer == 0) {
        execl(toolPath().c_str(), "calltrace", option, "-o", report.c_str(), "-p", number.c_str(), nullptr);
        _exit(99);
    }
    return tracer;
}

TEST_F(Processes, RunningProgramSurvivesTheEndOfTheTracer) {
    build(server);
    RunSettings settings;
    settings.directory = workspace.path();
    RunResult traced;
    settings.whileRunning = [&](pid_t server) {
        const std::string report = workspace.path("report");
        // Both threads have to be there, so that the tracer finds them.
        EXPECT_TRUE(waitUntil([&] {
            const std::filesystem::path process = "/proc/" + std::to_string(server);
            std::error_code none;
            const std::filesystem::directory_iterator threads(process / "task", none);
            return std::filesystem::read_symlink(process / "exe", none) == workspace.path("program") &&
                   std::distance(threads, {}) == 2;
        }));
        const pid_t tracer = traceRunning(server, "-r", report);
        EXPECT_TRUE(waitUntil([&] {
            const std::string text = workspace.read("report");
            return count(text, "tick(int n = 100") > 100 && lines(text).size() > 1000;
        }));
        kill(tracer, SIGINT);
        int status = 0;
        waitpid(tracer, &status, 0);
        EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << status;
        usleep(20000);
        kill(server, SIGUSR2);
    };
    const RunResult result = run({"./program"}, settings);
    expectClean(result);
    EXPECT_EQ(result.status, 21);
    EXPECT_EQ(result.out, "ready\nstill well\n");
    const std::string report = workspace.read("report");
    EXPECT_TRUE(contains(report, "tick(int n = 1000"));  // the second thread
}

TEST_F(Processes, TracingStopsAfterTheWantedNumberOfCalls) {
    build(R"(
#include <cstdio>
#include <thread>
#include <atomic>
std::atomic<int> calls{0};
void work(int n) { ++calls; }
void body() { for (int i = 0; i < 20000; ++i) work(i); }
int main() {
    std::thread a(body), b(body), c(body);
    a.join(); b.join(); c.join();
    std::printf("%d\n", calls.load());
    return 5;
}
)");
    for (const char* option : {"-c", "-r"}) {
        const RunResult result = trace({option, "-f", "work", "--max-calls", "100"});
        EXPECT_EQ(result.status, 5);
        if (option == std::string("-c")) {
            EXPECT_TRUE(contains(result.err, "     100  work ")) << result.err;
        } else {
            EXPECT_EQ(count(result.err, "work(int n = "), 100u);
        }
    }
}

// The tool lets a program go while its threads run into breakpoints. The signal of a breakpoint that a thread has reached
// in this very moment must not be left behind, because it would end the program. This depends on the moment: with
// this program it concerns a few of one hundred attempts.
TEST_F(Processes, ThreadsAtABreakpointSurviveTheLimitOfCalls) {
    build(R"(
#include <thread>
#include <vector>
void work(int) {}
int main() {
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) threads.emplace_back([] { for (int i = 0; i < 3000; ++i) work(i); });
    for (std::thread& thread : threads) thread.join();
    return 5;
}
)");
    for (int round = 0; round < 150; ++round) {
        const char* const option = round % 2 ? "-r" : "-c";
        const RunResult result = calltrace(workspace, {option, "-f", "work", "--max-calls", "20", "./program"});
        ASSERT_EQ(result.status, 5) << "in round " << round << ": " << result.err;
    }
}

TEST_F(Processes, ThreadsAtABreakpointSurviveTheEndOfTheTracer) {
    build(R"(
#include <atomic>
#include <csignal>
#include <thread>
#include <vector>
std::atomic<bool> stop{false};
void work(int) {}
int main() {
    std::signal(SIGUSR2, [](int) { stop = true; });
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) threads.emplace_back([] { while (!stop) work(1); });
    for (std::thread& thread : threads) thread.join();
    return 21;
}
)");
    RunSettings settings;
    settings.directory = workspace.path();
    settings.whileRunning = [&](pid_t server) {
        const std::filesystem::path process = "/proc/" + std::to_string(server);
        ASSERT_TRUE(waitUntil([&] {
            std::error_code none;
            return std::filesystem::read_symlink(process / "exe", none) == workspace.path("program") &&
                   std::distance(std::filesystem::directory_iterator(process / "task", none), {}) == 9;
        }));
        // Each round is slow if the tool is built with a sanitizer, and the program must end before its time is over.
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        for (int round = 0; round < 100 && std::chrono::steady_clock::now() < end; ++round) {
            const std::string name = "report" + std::to_string(round);
            const pid_t tracer = traceRunning(server, "-r", workspace.path(name));
            EXPECT_TRUE(waitUntil([&] { return count(workspace.read(name), "work(") > 10; }));
            kill(tracer, SIGINT);
            int status = 0;
            waitpid(tracer, &status, 0);
            std::filesystem::remove(workspace.path(name));
            ASSERT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << "in round " << round << ": " << status;
        }
        kill(server, SIGUSR2);
    };
    const RunResult result = run({"./program"}, settings);
    EXPECT_EQ(result.status, 21);
}

TEST_F(Processes, NothingRemainsWhenTheTracerIsKilled) {
    build("#include <unistd.h>\nvoid f() {}\nint main() { for (;;) { f(); usleep(1000); } }\n");
    RunSettings settings;
    settings.whileRunning = [&](pid_t tracer) {
        EXPECT_TRUE(waitUntil([&] { return count(workspace.read("report"), "f()") > 10; }));
        kill(tracer, SIGKILL);
    };
    const RunResult result = calltrace(workspace, {"-o", "report", "./program"}, settings);
    EXPECT_EQ(result.leftProcesses, 0);
    EXPECT_EQ(result.status, 137);
}

TEST_F(Processes, SignalsForTheTracerGoToTheProgram) {
    build(R"(
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
void handler(int signal) { std::printf("%d\n", signal); std::exit(3); }
int main() {
    std::signal(SIGTERM, handler);
    std::fclose(std::fopen("ready", "w"));
    for (;;) pause();
}
)");
    RunSettings settings;
    settings.whileRunning = [&](pid_t tracer) {
        EXPECT_TRUE(waitUntil([&] { return std::filesystem::exists(workspace.path("ready")); }));
        kill(tracer, SIGTERM);
    };
    const RunResult result = calltrace(workspace, {"./program"}, settings);
    expectClean(result);
    EXPECT_EQ(result.status, 3);
    EXPECT_EQ(result.out, "15\n");
    EXPECT_TRUE(contains(result.err, "handler(int signal = 15)"));
}

}  // namespace
