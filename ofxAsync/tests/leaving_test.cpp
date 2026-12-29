// Leaves main() in all situations that are dangerous for a program with threads, each many times in new processes.
#include <gtest/gtest.h>

#include <csignal>
#include <spawn.h>
#include <string>
#include <sys/wait.h>

extern char** environ;

namespace {

std::string resultOf(pid_t child) {
    int status = 0;
    if (waitpid(child, &status, 0) != child) return "lost";
    if (WIFSIGNALED(status)) return "ended by signal " + std::to_string(WTERMSIG(status));
    return "status " + std::to_string(WEXITSTATUS(status));
}

// Starts the program again and again, a few at the same time.
void check(int rounds, const char* program, const char* state, const char* storage) {
    char* const arguments[] = {const_cast<char*>(program), const_cast<char*>(state), const_cast<char*>(storage), nullptr};
    constexpr int atOnce = 4;
    for (int round = 0; round < rounds; round += atOnce) {
        pid_t children[atOnce] = {};
        for (pid_t& child : children) ASSERT_EQ(posix_spawn(&child, program, nullptr, nullptr, arguments, environ), 0);
        for (const pid_t child : children) EXPECT_EQ(resultOf(child), "status 0") << "in round " << round;
        if (::testing::Test::HasFailure()) return;
    }
}

class Leaving : public ::testing::TestWithParam<const char*> {};

TEST_P(Leaving, WithALocalPool) { check(100, LEAVE_MAIN, GetParam(), "local"); }
TEST_P(Leaving, WithAStaticPool) { check(100, LEAVE_MAIN, GetParam(), "static"); }
TEST_P(Leaving, WithTheAddon) { check(200, LEAVE_MAIN_ADDON, GetParam(), nullptr); }

INSTANTIATE_TEST_SUITE_P(States, Leaving, ::testing::Values("cancelled", "empty_tasks", "nested_tasks", "active"),
                         [](const auto& information) { return std::string(information.param); });

// std::exit() does not destroy local objects, so this can only be survived by a static pool.
TEST(Exiting, InACallback) {
    check(200, LEAVE_MAIN, "exit_by_callback", "static");
    check(200, LEAVE_MAIN_ADDON, "exit_by_callback", nullptr);
}

}  // namespace
