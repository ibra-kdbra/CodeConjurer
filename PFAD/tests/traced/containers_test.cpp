// Classes of the standard library.
#include "support/traced.h"

using namespace testing_support;

namespace {

const char* const source = R"(#include <array>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
struct Owner { int id; ~Owner() { id = 0; } };
void s(const std::string& a, std::string b, std::string* c, std::string_view d, std::wstring e, std::u16string f) {}
void v(const std::vector<int>& a, std::vector<std::string> b, std::vector<std::vector<int>> c, std::vector<bool> d, std::vector<Owner> e) {}
void a(std::array<int, 3> a, std::array<double, 2> b, std::array<int, 0> c) {}
void l(const std::list<int>& a, std::list<std::string> b, std::deque<int> c, std::deque<long> d) {}
void m(const std::map<int, std::string>& a, const std::map<std::string, int>& b, std::set<int> c, std::multiset<char> d) {}
void u(const std::unordered_map<int, int>& a, std::unordered_map<std::string, double> b) {}
void p(std::unique_ptr<int> a, std::shared_ptr<Owner> b, std::unique_ptr<int> c, const std::unique_ptr<Owner>& d) {}
void o(std::optional<int> a, std::optional<int> b, const std::optional<std::string>& c) {}
int main() {
    std::string text = "text";
    s("a\n", std::string(100, 'x'), &text, "view", L"wide", u"\u20ac");
    s("", std::string("a\0b", 3), nullptr, {}, L"", u"");
    v({1, 2, 3}, {"a", "b"}, {{1, 2}, {}, {3}}, {true, false}, std::vector<Owner>(2));
    v({}, {}, {}, {}, {});
    v(std::vector<int>(1000, 5), {}, {}, {}, {});
    a({1, 2, 3}, {0.5, 1.5}, {});
    std::deque<int> d;
    for (int i = 0; i < 1000; ++i) d.push_back(i);
    for (int i = 0; i < 598; ++i) d.pop_front();
    l({1, 2, 3}, {"x"}, {4, 5}, {});
    l({}, {}, d, {1});
    std::map<int, std::string> numbers;
    for (int i = 20; i > 0; --i) numbers[i] = std::to_string(i * i);
    std::set<int> set;
    for (int i = 0; i < 7; ++i) set.insert(i * 5 % 7);
    m(numbers, {{"one", 1}, {"two", 2}}, set, {'b', 'a', 'b'});
    m({}, {}, {}, {});
    u({{5, 25}}, {{"half", 0.5}});
    p(std::make_unique<int>(7), std::make_shared<Owner>(Owner{8}), nullptr, std::make_unique<Owner>(Owner{9}));
    o(5, std::nullopt, "text");
}
)";

class Containers : public ::testing::TestWithParam<std::size_t> {
protected:
    void SetUp() override { REQUIRE_TRACING(); }
};

INSTANTIATE_TEST_SUITE_P(Compilers, Containers, ::testing::Range(std::size_t{0}, compilers().size()),
                         [](const ::testing::TestParamInfo<std::size_t>& info) { return compilers()[info.param].name; });

TEST_P(Containers, SizeAndFirstElements) {
    Workspace workspace;
    workspace.write("test.cpp", source);
    ASSERT_TRUE(compile(workspace, "test.cpp", "program", {"-g", "-O0", "-std=c++17"}, compilers().at(GetParam())));
    std::vector<std::string> command{"--no-types", "--nesting", "4"};
    for (const char* name : {"s", "v", "a", "l", "m", "u", "p", "o"}) command.insert(command.end(), {"-f", name});
    command.push_back("./program");
    const RunResult result = calltrace(workspace, command);
    expectClean(result);
    EXPECT_EQ(result.status, 0);
    auto report = lines(withoutAddresses(result.err));
    for (std::string& line : report) line.resize(std::min(line.size(), line.rfind("   test.cpp:")));
    const std::vector<std::string> expected = {
        "s(a = \"a\\n\", b = \"" + std::string(80, 'x') +
            "\"..., c = ADDR -> \"text\", d = \"view\", e = L\"wide\", f = u\"\u20ac\")",
        "s(a = \"\", b = \"a\\x00b\", c = nullptr, d = \"\", e = L\"\", f = u\"\")",
        "v(a = {size = 3, [1, 2, 3]}, b = {size = 2, [\"a\", \"b\"]}, "
        "c = {size = 3, [{size = 2, [1, 2]}, {size = 0, []}, {size = 1, [3]}]}, d = VECTOR_BOOL, "
        "e = {size = 2, [{id = 0}, {id = 0}]})",
        "v(a = {size = 0, []}, b = {size = 0, []}, c = {size = 0, []}, d = VECTOR_BOOL, e = {size = 0, []})",
        "v(a = {size = 1000, [5, 5, 5, 5, 5, 5, 5, 5, ...]}, b = {size = 0, []}, c = {size = 0, []}, d = VECTOR_BOOL, "
        "e = {size = 0, []})",
        "a(a = [1, 2, 3], b = [0.5, 1.5], c = {})",
        "l(a = {size = 3, [1, 2, 3]}, b = {size = 1, [\"x\"]}, c = {size = 2, [4, 5]}, d = {size = 0, []})",
        "l(a = {size = 0, []}, b = {size = 0, []}, c = {size = 402, [598, 599, 600, 601, 602, 603, 604, 605, ...]}, "
        "d = {size = 1, [1]})",
        "m(a = {size = 20, [{first = 1, second = \"1\"}, {first = 2, second = \"4\"}, {first = 3, second = \"9\"}, "
        "{first = 4, second = \"16\"}, {first = 5, second = \"25\"}, {first = 6, second = \"36\"}, "
        "{first = 7, second = \"49\"}, {first = 8, second = \"64\"}, ...]}, "
        "b = {size = 2, [{first = \"one\", second = 1}, {first = \"two\", second = 2}]}, "
        "c = {size = 7, [0, 1, 2, 3, 4, 5, 6]}, d = {size = 3, [97 'a', 98 'b', 98 'b']})",
        "m(a = {size = 0, []}, b = {size = 0, []}, c = {size = 0, []}, d = {size = 0, []})",
        "u(a = {size = 1, [{first = 5, second = 25}]}, b = {size = 1, [{first = \"half\", second = 0.5}]})",
        "p(a = ADDR -> 7, b = ADDR -> {id = 8}, c = nullptr, d = ADDR -> {id = 9})",
        "o(a = 5, b = std::nullopt, c = \"text\")",
    };
    ASSERT_EQ(report.size(), expected.size()) << result.err;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        // How std::vector<bool> looks does not matter, it is shown like every other class.
        std::string line = report[i];
        if (const std::size_t start = line.find("d = {_M_impl"); start != std::string::npos)
            line.replace(start, line.find(", e = ") - start, "d = VECTOR_BOOL");
        else if (const std::size_t base = line.find("d = {std::_Bvector_base"); base != std::string::npos)
            line.replace(base, line.find(", e = ") - base, "d = VECTOR_BOOL");
        EXPECT_EQ(line, expected[i]);
    }
}

}  // namespace
