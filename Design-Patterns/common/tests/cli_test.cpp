// The command line with a small catalogue of its own. The real one is tested in tests/program_test.cpp.

#include "common/errors.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <new>
#include <ostream>

namespace {

using namespace patterns;
using support::contains;

const Explanation explanation{"Intent.", "Problem.", {{"A", "role"}}, "Use.", "Avoid.", "Modern.", "None"};

Lesson lesson(const char* name, const char* title, void (*run)(const Options&, Console&)) {
    return {name, title, "does something", explanation, {Option::number("n", "a number", {1, 9}).with_default("1")}, run};
}

const Catalogue catalogue = {
    {"first",
     {lesson("state", "State", [](const Options& o, Console& c) { c.out << "state " << o.number("n") << '\n'; }),
      lesson("strategy", "Strategy", [](const Options&, Console&) { throw InputError("wrong input"); })}},
    {"second",
     {lesson("abstract-factory", "Abstract Factory", [](const Options&, Console&) { throw std::bad_alloc(); }),
      lesson("observer", "Observer", [](const Options&, Console& c) { c.out << "observed\n"; }),
      lesson("states", "States", [](const Options&, Console&) { throw std::length_error("too long"); })}},
};

support::Result run(const std::vector<std::string>& arguments) { return support::run(catalogue, arguments); }

TEST(Cli, ListsAllPatterns) {
    const auto result = run({"list"});
    EXPECT_EQ(result.status, 0);
    EXPECT_EQ(result.out,
              "state             first   does something\n"
              "strategy          first   does something\n"
              "abstract-factory  second  does something\n"
              "observer          second  does something\n"
              "states            second  does something\n");
    EXPECT_EQ(result.err, "");
}

TEST(Cli, AcceptsOtherSpellingsAndBeginnings) {
    for (const char* name : {"observer", "Observer", "OBS", "o"}) EXPECT_EQ(run({"run", name}).out, "observed\n") << name;
    for (const char* name : {"abstract-factory", "Abstract Factory", "abstract_factory", "a"}) {
        EXPECT_TRUE(contains(run({"show", name}).out, "Abstract Factory (second)")) << name;
    }
    EXPECT_EQ(run({"run", "state"}).out, "state 1\n");  // a whole name wins, although it is also a beginning
}

TEST(Cli, ReportsUnclearAndUnknownNames) {
    auto result = run({"run", "stat"});
    EXPECT_EQ(result.status, 2);
    EXPECT_EQ(result.err, "patterns: \"stat\" is not unique: state, states\n");
    EXPECT_EQ(run({"run", "s"}).err, "patterns: \"s\" is not unique: state, strategy, states\n");
    result = run({"run", "obsever"});
    EXPECT_EQ(result.status, 2);
    EXPECT_EQ(result.err, "patterns: unknown pattern \"obsever\"; did you mean observer?\n");
    EXPECT_TRUE(contains(run({"show", "zzzzzzzz"}).err, "see \"patterns list\""));
    EXPECT_TRUE(contains(run({"show", ""}).err, "is empty"));
    EXPECT_EQ(run({"show", std::string(1'000'000, 'x')}).status, 2);
}

TEST(Cli, CountsTheDistanceOfWords) {
    EXPECT_EQ(distance("", ""), 0U);
    EXPECT_EQ(distance("", "abc"), 3U);
    EXPECT_EQ(distance("observer", "obsever"), 1U);
    EXPECT_EQ(distance("proxy", "porxy"), 1U);  // neighbours exchanged
    EXPECT_EQ(distance("kitten", "sitting"), 3U);
}

TEST(Cli, StatusTellsWhatWentWrong) {
    EXPECT_EQ(run({"run", "strategy"}).status, 1);
    EXPECT_EQ(run({"run", "strategy"}).err, "patterns: wrong input\n");
    EXPECT_EQ(run({"run", "abstract-factory"}).status, 1);
    EXPECT_EQ(run({"run", "abstract-factory"}).err, "patterns: not enough memory\n");
    EXPECT_EQ(run({"run", "states"}).status, 1);
    for (const std::vector<std::string>& wrong : std::vector<std::vector<std::string>>{
             {},
             {""},
             {"walk"},
             {"run"},
             {"show"},
             {"list", "more"},
             {"--help", "more"},
             {"--version", "more"},
             {"show", "state", "more"},
             {"show", "--all"},
             {"run", "--trace"},
             {"run", "state", "more"},
             {"run", "state", "--unknown"},
             {"run", "state", "--n"},
             {"run", "state", "--n", "10"},
             {"run", "--all", "--n", "1"},
             {"run", "--all", "state"},
         }) {
        const auto result = run(wrong);
        EXPECT_EQ(result.status, 2);
        EXPECT_EQ(result.out, "");
        EXPECT_EQ(result.err.compare(0, 10, "patterns: "), 0);
        EXPECT_EQ(result.err.back(), '\n');
    }
}

TEST(Cli, ExplainsItself) {
    EXPECT_TRUE(contains(run({"--help"}).out, "usage: patterns list"));
    EXPECT_EQ(run({"--version"}).out, "patterns 1.0.0\n");
    const auto help = run({"run", "state", "--help"});
    EXPECT_EQ(help.status, 0);
    EXPECT_TRUE(contains(help.out, "--n N    a number (1 to 9, default: 1)")) << help.out;
    EXPECT_TRUE(contains(help.out, "--trace"));
    EXPECT_EQ(run({"run", "state", "--wrong", "--help"}).status, 0);
}

TEST(Cli, RunsEverythingWithHeadings) {
    const Catalogue working = {{"one", {catalogue[0].lessons[0], catalogue[1].lessons[1]}}};
    EXPECT_EQ(support::run(working, {"run", "--all"}).out,
              "State (one)\n===========\nstate 1\n\nObserver (one)\n==============\nobserved\n");
}

}  // namespace
