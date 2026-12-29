// A very small frame for tests, so that nothing has to be installed for them.
//
//   TEST(rules, castling) { CHECK(...); CHECK_EQUAL(a, b); }
//
// The program runs all tests, or those of the groups named on its command line.
#pragma once

#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace check {

struct Test {
    std::string group;
    std::string name;
    std::function<void()> run;
};

inline std::vector<Test>& all() {
    static std::vector<Test> tests;
    return tests;
}

inline int& failures() {
    static int count = 0;
    return count;
}

struct Adder {
    Adder(const char* group, const char* name, std::function<void()> run) { all().push_back({group, name, std::move(run)}); }
};

inline void report(const char* file, int line, const std::string& text) {
    if (++failures() <= 50) std::cerr << file << ":" << line << ": " << text << "\n";
}

template <typename T>
std::string show(const T& value) {
    std::ostringstream stream;
    stream << value;
    return stream.str();
}

template <typename A, typename B>
void equal(const char* file, int line, const char* text, const A& a, const B& b) {
    if (!(a == b)) report(file, line, std::string(text) + "\n    is       " + show(a) + "\n    expected " + show(b));
}

inline int main(int argc, char** argv) {
    int done = 0;
    for (const Test& test : all()) {
        bool wanted = argc < 2;
        for (int i = 1; i < argc; ++i) wanted = wanted || test.group == argv[i];
        if (!wanted) continue;
        const int before = failures();
        test.run();
        ++done;
        std::cout << (failures() == before ? "ok     " : "FAILED ") << test.group << "." << test.name << std::endl;
    }
    if (done == 0) {
        std::cerr << "no test has this name\n";
        return 1;
    }
    return failures() ? 1 : 0;
}

}  // namespace check

#define TEST(group, name)                                                      \
    static void test_##group##_##name();                                       \
    static const check::Adder adder_##group##_##name(#group, #name, test_##group##_##name); \
    static void test_##group##_##name()

#define CHECK(condition) \
    do {                 \
        if (!(condition)) check::report(__FILE__, __LINE__, #condition); \
    } while (false)

#define CHECK_EQUAL(value, expected) check::equal(__FILE__, __LINE__, #value, value, expected)
