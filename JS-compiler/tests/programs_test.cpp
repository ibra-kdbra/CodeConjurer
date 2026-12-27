// The programs in tests/programs: all ways have to give the stored output. The
// outputs come from node, see compare_with_node.js.
#include "support.h"

#include <gtest/gtest.h>
#include <string>
#include <utility>
#include <vector>

namespace jsteps::testing {
namespace {

class StoredProgram : public ::testing::TestWithParam<std::string> {
protected:
    std::string text = readWholeFile(GetParam() + ".js");
    std::string wanted = readWholeFile(GetParam() + ".out");
};

TEST_P(StoredProgram, GivesTheStoredOutputInAllWays) {
    const Outcome outcome = runEverywhere(text);
    EXPECT_EQ(outcome.output, wanted);
    // scopes.js ends with an error on purpose, to show the report.
    const bool fails = GetParam().find("scopes") != std::string::npos;
    EXPECT_EQ(outcome.status, fails ? 1 : 0) << outcome;
    EXPECT_EQ(outcome.messages.empty(), !fails) << outcome.messages;
}

// Collecting at every possible moment finds values that the heap was not told of.
TEST_P(StoredProgram, SurvivesConstantCollection) {
    // Endless recursion would take too long here with the usual limit.
    RunOptions options;
    options.maxCallDepth = 200;
    // Two programs do the same many times, which would take too long as well.
    for (const auto& [usual, fewer] : std::vector<std::pair<std::string, std::string>>{
             {"const rounds = 150;", "const rounds = 5;"}, {"const rounds = 8;", "const rounds = 1;"}}) {
        if (const std::size_t at = text.find(usual); at != std::string::npos) {
            text.replace(at, usual.size(), fewer);
        }
    }
    for (const Route route : {Route::Interpreter, Route::Machine}) {
        options.collectAlways = false;
        const Outcome usual = run(text, route, options);
        options.collectAlways = true;
        EXPECT_EQ(run(text, route, options), usual) << nameOf(route);
    }
}

INSTANTIATE_TEST_SUITE_P(Files, StoredProgram, ::testing::ValuesIn(programFiles()), [](const auto& info) {
    return info.param.substr(info.param.find_last_of('/') + 1);
});

TEST(StoredPrograms, AreFound) { EXPECT_GE(programFiles().size(), 18u); }

}  // namespace
}  // namespace jsteps::testing
