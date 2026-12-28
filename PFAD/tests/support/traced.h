// Programs that are compiled by the test and run under the tracer.
#pragma once

#include "support/run.h"

#include <gtest/gtest.h>
#include <string>
#include <vector>

namespace testing_support {

struct Compiler {
    std::string name;  // GCC or Clang
    std::string cpp;
    std::string c;
};

// Those that were found when the tests were built. The first one is always there.
const std::vector<Compiler>& compilers();

// Compiles one file in the workspace; the compiler is chosen by the extension. The test fails with the messages of
// the compiler if it does not succeed.
::testing::AssertionResult compile(const Workspace& workspace, const std::string& source, const std::string& program,
                                   const std::vector<std::string>& flags = {"-g", "-O0"},
                                   const Compiler& compiler = compilers().front());
// Whether a compiler and linker accept these flags at all.
bool accepts(const Compiler& compiler, const std::vector<std::string>& flags);

std::string toolPath();
// Runs `calltrace` in the workspace.
RunResult calltrace(const Workspace& workspace, std::vector<std::string> arguments, RunSettings settings = {});

// Nothing if programs can be traced here, or the reason.
std::string obstacleToTracing();

// Checks that the tool ended without a time-out, that no process is left, and that the program behaved as without it.
void expectClean(const RunResult& result);

}  // namespace testing_support

// Tests that need ptrace begin with this line.
#define REQUIRE_TRACING()                                                                                   \
    do {                                                                                                    \
        const std::string obstacle = ::testing_support::obstacleToTracing();                                \
        if (!obstacle.empty()) GTEST_SKIP() << "programs cannot be traced here: " << obstacle;              \
    } while (false)
