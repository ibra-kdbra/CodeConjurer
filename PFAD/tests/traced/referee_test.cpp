// The debugger gdb shows arguments, too. Both must agree. The test is skipped if gdb is not installed.
#include "support/traced.h"

#include <algorithm>

using namespace testing_support;

namespace {

const char* const source = R"(struct Point { int x, y; };
struct Shape { Point corner; double area; const char* name; };
struct Bits { int a : 3; unsigned b : 7; bool c : 1; };
enum class Kind { food = 1, tool = 2 };
enum Color { red, green };
namespace shop {
int numbers(short a, unsigned b, long long c, unsigned long long d, bool e) { return a; }
double floats(float a, double b, long double c, double d, double e, double f, double g, double h, double i, double j) { return b; }
char characters(char a, char b, const char* c, const char* d) { return a; }
Kind enumerations(Kind a, Color b, Kind c) { return a; }
}
int many(int a, long b, short c, char d, int e, int f, int g, long h, short i, char j) { return j; }
Shape structures(Point a, Shape b, const Shape& c, Bits d) { return b; }
struct Counter {
    int value;
    int add(int n, Point p) { return value += n; }
    static int sum(int a, int b) { return a + b; }
};
template <typename T> T larger(T a, T b) { return a < b ? b : a; }
int main() {
    shop::numbers(-7, 4000000000u, -1ll << 40, ~0ull, true);
    shop::floats(0.625f, -0.5, 1.5L, 1, 2, 3, 4, 5, 1e100, -0.0);
    shop::characters('A', '\n', "text\t\"quoted\"", nullptr);
    shop::enumerations(Kind::tool, green, Kind::food);
    many(1, 2, 3, 'x', 5, 6, 7, 8, -9, 'y');
    structures({1, -2}, {{3, 4}, 0.5, "box"}, {{5, 6}, 0.125, ""}, {-1, 100, true});
    Counter counter{5};
    counter.add(3, {7, 8});
    Counter::sum(4, 5);
    larger<long>(1, 2);
    larger(0.25, 0.125);
}
)";

// Without the differences in the way of writing: spaces, and gdb writes nothing for pointers without addresses.
std::string simplified(std::string text) {
    text = withoutAddresses(text);
    for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
             {"ADDR -> {value = 5}", ""}, {"ADDR -> ", ""}, {"@ADDR: ", ""}, {"nullptr", ""}, {" = ", "="}, {" (", "("}}) {
        for (std::size_t i = 0; (i = text.find(from, i)) != std::string::npos; i += to.size())
            text.replace(i, from.size(), to);
    }
    return text;
}

class Referee : public ::testing::TestWithParam<std::size_t> {};

INSTANTIATE_TEST_SUITE_P(Compilers, Referee, ::testing::Range(std::size_t{0}, compilers().size()),
                         [](const ::testing::TestParamInfo<std::size_t>& info) { return compilers()[info.param].name; });

TEST_P(Referee, SeesTheSameArguments) {
    REQUIRE_TRACING();
    const RunResult version = run({"gdb", "--version"});
    if (version.status != 0) GTEST_SKIP() << "gdb is not installed";
    Workspace workspace;
    workspace.write("test.cpp", source);
    ASSERT_TRUE(compile(workspace, "test.cpp", "program", {"-g", "-O0"}, compilers().at(GetParam())));

    std::string script = "set pagination off\nset confirm off\nset debuginfod enabled off\nset print address off\n"
                         "set print frame-arguments all\nset print entry-values no\n";
    // The lines of the functions, without main.
    for (const int line : {7, 8, 9, 10, 12, 13, 16, 17, 19})
        script += "break test.cpp:" + std::to_string(line) + "\ncommands\nsilent\nframe\ncontinue\nend\n";
    script += "run\nquit\n";
    workspace.write("script", script);
    RunSettings settings;
    settings.directory = workspace.path();
    const RunResult debugger = run({"gdb", "-nx", "-batch", "-x", "script", "./program"}, settings);
    std::vector<std::string> fromDebugger;
    for (std::string line : lines(debugger.out)) {
        if (line.compare(0, 4, "#0  ") != 0) continue;
        line.erase(0, 4);
        line.erase(line.rfind(") at ") + 1);
        fromDebugger.push_back(simplified(line));
    }
    if (fromDebugger.empty()) GTEST_SKIP() << "gdb could not run the program: " << debugger.err;

    const RunResult own = calltrace(workspace, {"--no-types", "-x", "main", "./program"});
    expectClean(own);
    std::vector<std::string> fromTool;
    for (std::string line : lines(own.err)) {
        line.erase(line.rfind("   test.cpp:"));
        fromTool.push_back(simplified(line));
    }
    EXPECT_EQ(fromTool.size(), 10u);
    ASSERT_EQ(fromTool.size(), fromDebugger.size()) << debugger.out;
    for (std::size_t i = 0; i < fromTool.size(); ++i) EXPECT_EQ(fromTool[i], fromDebugger[i]);
}

}  // namespace
