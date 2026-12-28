#include "readable_names.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <stdexcept>

#include "isolated_worker.h"

namespace abidump {
namespace {

ReadableName one(std::string_view name) { return make_readable({name})[0]; }

TEST(ReadableNames, OrdinaryNames) {
    EXPECT_EQ(one("_ZN3Car4openEib").text, "Car::open(int, bool)");
    EXPECT_EQ(one("_ZTV3Car").text, "vtable for Car");
    EXPECT_EQ(one("_ZN5ShapeB2v2D1Ev").text, "Shape[abi:v2]::~Shape()") << "a class with an ABI tag";
    EXPECT_EQ(one("_ZN5ShapeB2v2C1Ev").text, "Shape[abi:v2]::Shape()");
    EXPECT_EQ(one("_ZN12_GLOBAL__N_13foo3barEv").text, "(anonymous namespace)::foo::bar()");
    EXPECT_EQ(one("_Z1fv.part.0").status, NameStatus::readable);
}

TEST(ReadableNames, CNamesAreNotTheCodesOfTypes) {
    std::vector<std::string> names = {"Pc", "PKc", "St", "Sa", "Ss", "Dn", "DpT_", "main", "", "_", "_z", "Z1fv", "__Z1fv"};
    for (char c = 'a'; c <= 'z'; ++c) names.emplace_back(1, c);
    for (char a = 'a'; a <= 'z'; ++a) {
        for (char b = 'a'; b <= 'z'; ++b) names.push_back({a, b});
    }
    for (const std::string& name : names) {
        EXPECT_EQ(one(name).text, name);
        EXPECT_EQ(one(name).status, NameStatus::not_mangled) << name;
    }
}

TEST(ReadableNames, WhatTheRuntimeDoesNotKnowStaysAsItIs) {
    for (const char* name : {"_Z", "_ZZ", "_Z3", "_ZN3Car", "_Z99999999999999999999f", "_ZTV", "_Z\x01", "_ZNSt"}) {
        EXPECT_EQ(one(name).text, name);
        EXPECT_EQ(one(name).status, NameStatus::unknown) << name;
    }
}

/// `f(void (*)(A, A), void (*)(those two), ...)`: every step repeats everything before it.
std::string doubling_name(int steps) {
    std::string name = "_Z1fP1A";
    const std::string digits = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    const auto reference = [&](int number) {  // S_, S0_, S1_, ...
        if (number == 0) return std::string("S_");
        std::string text;
        for (int rest = number - 1;; rest /= 36) {
            text.insert(text.begin(), digits[static_cast<std::size_t>(rest % 36)]);
            if (rest < 36) break;
        }
        return "S" + text + "_";
    };
    int number = 1;  // of the newest type
    for (int i = 0; i < steps; ++i) {
        name += "PFv" + reference(number) + reference(number) + "E";
        number += 2;  // the function and the pointer to it
    }
    return name;
}

TEST(ReadableNames, TheBoundIsNeverTooSmall) {
    for (int steps = 1; steps < 9; ++steps) {
        const std::string name = doubling_name(steps);
        const ReadableName result = one(name);
        ASSERT_EQ(result.status, NameStatus::readable) << name;
        EXPECT_GT(result.text.size(), std::size_t{4} << steps) << "the test name does not grow";
        EXPECT_LE(result.text.size(), expansion_limit(name)) << name;
    }
    for (const char* name : {"_ZNSt12basic_stringIcSt11char_traitsIcESaIcEEC1Ev", "_ZNSsC1ERKSs", "_Z1fIJiciciciEEvDpT_", "_ZN1AC1EvC1C1C1",
                             "_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9push_backEc", "_Z1fSsSiSoSdSs"}) {
        EXPECT_LE(one(name).text.size(), expansion_limit(name)) << name;
    }
}

TEST(ReadableNames, NameThatWouldFillTheMemory) {
    const std::string name = doubling_name(40);  // about 10^12 characters
    EXPECT_LT(name.size(), 500u);
    const auto start = std::chrono::steady_clock::now();
    const std::vector<ReadableName> results = make_readable({"_Z4gooda", name, "_Z4goodb"});
    EXPECT_EQ(results[0].text, "good(signed char)");
    EXPECT_EQ(results[1].text, name);
    EXPECT_EQ(results[1].status, NameStatus::refused);
    EXPECT_EQ(results[2].text, "good(bool)");
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(30));
}

TEST(ReadableNames, ResultLongerThanTheLimit) {
    int steps = 1;
    while ((std::size_t{4} << steps) < 2 * max_readable_length) ++steps;
    EXPECT_EQ(one(doubling_name(steps)).status, NameStatus::refused);
}

TEST(ReadableNames, LongNames) {
    const auto pointers = [](std::size_t length) { return "_Z1f" + std::string(length - 5, 'P') + "i"; };
    EXPECT_EQ(one(pointers(max_mangled_length + 1)).status, NameStatus::refused);
    EXPECT_EQ(one(pointers(100000)).status, NameStatus::refused) << "it would exhaust the stack";
    EXPECT_EQ(one(pointers(1000)).text, "f(int" + std::string(995, '*') + ")");
    // Just within the limit it depends on the runtime whether there is a result. Nothing may crash.
    const std::string longest = pointers(max_mangled_length);
    const ReadableName result = one(longest);
    EXPECT_EQ(result.text, result.status == NameStatus::readable ? "f(int" + std::string(longest.size() - 5, '*') + ")" : longest);
}

TEST(ReadableNames, ManyHostileNamesTogether) {
    std::vector<std::string> names;
    for (int i = 0; i < 300; ++i) names.push_back(doubling_name(30 + i % 40) + std::to_string(i % 10));
    std::vector<std::string_view> views(names.begin(), names.end());
    const auto start = std::chrono::steady_clock::now();
    const std::vector<ReadableName> results = make_readable(views);
    for (std::size_t i = 0; i < names.size(); ++i) EXPECT_EQ(results[i].text, names[i]);
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(60));
}

TEST(NameBook, KeepsVersionsAndCounts) {
    NameBook book;
    book.want("_ZN3Car4openEv@@LIB_2");
    book.want("_ZN3Car4openEv");
    book.want("puts@GLIBC_2.2.5");
    book.want("_Zbad");
    book.resolve();
    EXPECT_EQ(book.readable("_ZN3Car4openEv@@LIB_2"), "Car::open()@@LIB_2");
    EXPECT_EQ(book.readable("_ZN3Car4openEv"), "Car::open()");
    EXPECT_EQ(book.readable("puts@GLIBC_2.2.5"), "puts@GLIBC_2.2.5");
    EXPECT_EQ(book.unknown_names(), 1u);
    EXPECT_EQ(book.refused_names(), 0u);
}

TEST(Signatures, LastPartOfTheName) {
    const struct {
        const char *name, *signature;
    } cases[] = {
        {"Car::open(int, bool)", "open(int, bool)"},
        {"ns::Car::name() const", "name() const"},
        {"non-virtual thunk to Car::tune(double)", "tune(double)"},
        {"virtual thunk to Car::tune(double)", "tune(double)"},
        {"covariant return thunk to Car::clone()", "clone()"},
        {"(anonymous namespace)::Car::open()", "open()"},
        {"make(int)::Local::go()", "go()"},
        {"make(int) const::Local::go(char)", "go(char)"},
        {"Box<ns::Item>::get(ns::Item const&)", "get(ns::Item const&)"},
        {"Car::operator()(int)", "operator()(int)"},
        {"Car::operator<(Car const&) const", "operator<(Car const&) const"},
        {"Car::operator->() const", "operator->() const"},
        {"Car::operator std::string()", "operator std::string()"},
        {"operators::open()", "open()"},
        {"Car::~Car()", "~Car()"},
        {"Box<decltype (a->b)>::get()", "get()"},
        {"plain", "plain"},
        {"", ""},
        {"broken(", "broken("},
        {"a::", ""},
    };
    for (const auto& c : cases) EXPECT_EQ(signature_of(c.name), c.signature) << c.name;
}

TEST(Signatures, AFunctionCanBeCalledD1) {
    EXPECT_EQ(destructor_kind("_ZN3CarD1Ev", "Car::~Car()"), DestructorKind::complete);
    EXPECT_EQ(destructor_kind("_ZN1A2D1Ev", "A::D1()"), DestructorKind::none);
}

#if defined(__unix__) || defined(__APPLE__)
TEST(IsolatedWorker, ACrashCostsOneTask) {
    const auto results = run_isolated(
        20,
        [](std::size_t i) -> std::string {
            if (i == 7) std::abort();
            if (i == 11) throw std::runtime_error("no");
            return std::to_string(i * i);
        },
        WorkLimits());
    ASSERT_TRUE(results);
    for (std::size_t i = 0; i < 20; ++i) {
        EXPECT_EQ((*results)[i].has_value(), i != 7 && i != 11) << i;
        EXPECT_EQ((*results)[i].value_or(std::to_string(i * i)), std::to_string(i * i));
    }
}

TEST(IsolatedWorker, EndlessTaskIsStopped) {
    WorkLimits limits;
    limits.task_milliseconds = 50;
    const auto results = run_isolated(
        3,
        [](std::size_t i) -> std::string {
            for (volatile bool forever = i == 1; forever;) {
            }
            return "done";
        },
        limits);
    ASSERT_TRUE(results);
    EXPECT_EQ((*results)[0], "done");
    EXPECT_FALSE((*results)[1]);
    EXPECT_EQ((*results)[2], "done");
}

TEST(IsolatedWorker, LargeAndManyResults) {
    const auto text = [](std::size_t i) { return std::string(i % 100 == 0 ? 200000 : i % 50, static_cast<char>('a' + i % 26)); };
    const auto results = run_isolated(5000, text, WorkLimits());
    ASSERT_TRUE(results);
    for (std::size_t i = 0; i < 5000; ++i) ASSERT_EQ((*results)[i], text(i)) << i;
}

TEST(IsolatedWorker, OutputHasALimit) {
    WorkLimits limits;
    limits.total_output = 1000;
    const auto results = run_isolated(10, [](std::size_t) { return std::string(300, 'x'); }, limits);
    ASSERT_TRUE(results);
    EXPECT_TRUE((*results)[2]);
    EXPECT_FALSE((*results)[3]);
    EXPECT_FALSE((*results)[9]);
}
#endif

}  // namespace
}  // namespace abidump
