// A very small test frame: TEST(name) { CHECK(...); }, one program for many tests, chosen by name on the command line.
#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace check {

struct Test {
    const char* name;
    void (*run)();
};
inline std::vector<Test>& tests() {
    static std::vector<Test> all;
    return all;
}
inline int& failures() {
    static int count = 0;
    return count;
}
struct Registration {
    Registration(const char* name, void (*run)()) { tests().push_back({name, run}); }
};
inline void fail(const char* file, int line, const std::string& what) {
    if (++failures() <= 20) std::fprintf(stderr, "%s:%d: %s\n", file, line, what.c_str());
}
template <class A, class B>
void equal(const char* file, int line, const char* text, const A& a, const B& b) {
    if (a == b) return;
    std::ostringstream out;
    out << text << ": " << a << " and " << b;
    fail(file, line, out.str());
}
inline void near(const char* file, int line, const char* text, double a, double b, double tolerance) {
    if (std::abs(a - b) <= tolerance) return;
    std::ostringstream out;
    out.precision(12);
    out << text << ": " << a << " and " << b << " differ by more than " << tolerance;
    fail(file, line, out.str());
}

// `list` prints the names, a name runs one test, nothing runs all.
inline int main(int argc, char** argv) {
    bool any = false;
    for (const Test& test : tests()) {
        if (argc > 1 && std::strcmp(argv[1], "list") == 0) {
            std::puts(test.name);
            any = true;
            continue;
        }
        if (argc > 1 && std::strcmp(argv[1], test.name) != 0) continue;
        any = true;
        const int before = failures();
        test.run();
        std::printf("%-6s %s\n", failures() == before ? "ok" : "FAILED", test.name);
        std::fflush(stdout);
    }
    if (!any) std::fprintf(stderr, "no such test\n");
    return any && failures() == 0 ? 0 : 1;
}

}  // namespace check

#define TEST(name)                                                         \
    static void test_##name();                                             \
    static const check::Registration registration_##name(#name, test_##name); \
    static void test_##name()
#define CHECK(condition) \
    do { if (!(condition)) check::fail(__FILE__, __LINE__, "not true: " #condition); } while (false)
#define CHECK_EQUAL(a, b) check::equal(__FILE__, __LINE__, #a " == " #b, (a), (b))
#define CHECK_NEAR(a, b, tolerance) check::near(__FILE__, __LINE__, #a " ~ " #b, (a), (b), (tolerance))
#define NOTE_FAILURE(text) check::fail(__FILE__, __LINE__, (text))
