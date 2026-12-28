#include "support/traced.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <unistd.h>

namespace testing_support {

const std::vector<Compiler>& compilers() {
    static const std::vector<Compiler> all = [] {
        std::vector<Compiler> out;
        const Compiler known[] = {{"GCC", CALLTRACE_TEST_GXX, CALLTRACE_TEST_GCC},
                                  {"Clang", CALLTRACE_TEST_CLANGXX, CALLTRACE_TEST_CLANG}};
        for (const Compiler& compiler : known)
            if (!compiler.cpp.empty() && !compiler.c.empty()) out.push_back(compiler);
        return out;
    }();
    return all;
}

::testing::AssertionResult compile(const Workspace& workspace, const std::string& source, const std::string& program,
                                   const std::vector<std::string>& flags, const Compiler& compiler) {
    const bool isC = source.size() > 2 && source.compare(source.size() - 2, 2, ".c") == 0;
    std::vector<std::string> command{isC ? compiler.c : compiler.cpp};
    command.push_back(source);
    command.insert(command.end(), flags.begin(), flags.end());
    command.insert(command.end(), {"-o", program});
    RunSettings settings;
    settings.directory = workspace.path();
    settings.seconds = 300;
    const RunResult result = run(command, settings);
    if (result.status == 0) return ::testing::AssertionSuccess();
    return ::testing::AssertionFailure() << compiler.name << " cannot compile " << source << ":\n" << result.err;
}

bool accepts(const Compiler& compiler, const std::vector<std::string>& flags) {
    Workspace workspace;
    workspace.write("probe.cpp", "int main() { return 0; }\n");
    return static_cast<bool>(compile(workspace, "probe.cpp", "probe", flags, compiler));
}

std::string toolPath() { return CALLTRACE_TEST_TOOL; }

RunResult calltrace(const Workspace& workspace, std::vector<std::string> arguments, RunSettings settings) {
    arguments.insert(arguments.begin(), toolPath());
    if (settings.directory.empty()) settings.directory = workspace.path();
    return run(arguments, settings);
}

std::string obstacleToTracing() {
    static const std::string obstacle = []() -> std::string {
        const pid_t child = fork();
        if (child == 0) {
            pause();
            _exit(0);
        }
        const bool works = ptrace(PTRACE_SEIZE, child, 0, 0) == 0;
        const int error = errno;
        kill(child, SIGKILL);
        waitpid(child, nullptr, 0);
        return works ? std::string() : std::string(strerror(error));
    }();
    return obstacle;
}

void expectClean(const RunResult& result) {
    EXPECT_FALSE(result.timedOut);
    EXPECT_EQ(result.leftProcesses, 0);
}

}  // namespace testing_support
