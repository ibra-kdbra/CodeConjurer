// Large programs and many calls. The limits are far above what is measured, so that a slow computer passes, too.
#include "support/traced.h"

#include <chrono>

using namespace testing_support;

namespace {

double secondsOf(const std::function<void()>& work) {
    const auto start = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

TEST(Large, ProgramWithTenThousandFunctions) {
    REQUIRE_TRACING();
    Workspace workspace;
    std::string source;
    for (int i = 0; i < 10000; ++i) source += "int f" + std::to_string(i) + "(int n) { return n; }\n";
    source += "int main() { return f9999(f0(7)); }\n";
    workspace.write("large.cpp", source);
    ASSERT_TRUE(compile(workspace, "large.cpp", "large"));
    RunResult result;
    const double seconds = secondsOf([&] { result = calltrace(workspace, {"./large"}); });
    expectClean(result);
    EXPECT_EQ(result.status, 7);
    EXPECT_EQ(result.err, "main()   large.cpp:10001\n  f0(int n = 7)   large.cpp:1\n  f9999(int n = 7)   large.cpp:10000\n");
    RecordProperty("milliseconds", static_cast<int>(seconds * 1000));
    EXPECT_LT(seconds, 30);
    const RunResult list = calltrace(workspace, {"--list", "./large"});
    EXPECT_EQ(lines(list.out).size(), 10001u);
}

TEST(Large, ManyCalls) {
    REQUIRE_TRACING();
    Workspace workspace;
    workspace.write("many.cpp", "int f(int n) { return n; }\nint main() { int s = 0; for (int i = 0; i < 20000; ++i) s += f(i); return s == 199990000 ? 0 : 1; }\n");
    ASSERT_TRUE(compile(workspace, "many.cpp", "many"));
    RunResult result;
    const double seconds = secondsOf([&] { result = calltrace(workspace, {"-r", "-f", "f", "-o", "report", "./many"}); });
    expectClean(result);
    EXPECT_EQ(result.status, 0);
    const auto report = lines(workspace.read("report"));
    ASSERT_EQ(report.size(), 40000u);
    EXPECT_EQ(report[0], "f(int n = 0)   many.cpp:1");
    EXPECT_EQ(report[39998], "f(int n = 19999)   many.cpp:1");
    EXPECT_EQ(report[39999], "= 19999");
    RecordProperty("callsPerSecond", static_cast<int>(20000 / seconds));
    EXPECT_LT(seconds, 60);
}

// Every active call needs a little memory in the tool, and finding the depth must not take longer and longer.
TEST(Large, DeepRecursion) {
    REQUIRE_TRACING();
    Workspace workspace;
    workspace.write("deep.cpp", "int down(int n) { return n == 0 ? 0 : 1 + down(n - 1); }\nint main() { return down(5000) == 5000 ? 0 : 1; }\n");
    ASSERT_TRUE(compile(workspace, "deep.cpp", "deep"));
    const RunResult result = calltrace(workspace, {"-r", "-o", "report", "-d", "5002", "./deep"});
    expectClean(result);
    EXPECT_EQ(result.status, 0);
    const auto report = lines(workspace.read("report"));
    ASSERT_EQ(report.size(), 10004u);
    // From some depth on it is written as a number.
    EXPECT_EQ(report[200], std::string(400, ' ') + "down(int n = 4801)   deep.cpp:1");
    EXPECT_EQ(report[201], std::string(400, ' ') + "(201) down(int n = 4800)   deep.cpp:1");
    EXPECT_EQ(report[5001], std::string(400, ' ') + "(5001) down(int n = 0)   deep.cpp:1");
    EXPECT_EQ(report[5002], std::string(400, ' ') + "(5001) = 0");
}

}  // namespace
