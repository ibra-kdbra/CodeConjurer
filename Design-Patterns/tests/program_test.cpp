// The command line with all patterns, and hostile input for every option that takes a text.

#include "common/text.hpp"
#include "lessons.hpp"  // generated: all_lessons()
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <set>

namespace {

using support::contains;

const patterns::Catalogue& catalogue() {
    static const patterns::Catalogue all = patterns::all_lessons();
    return all;
}

support::Result run(const std::vector<std::string>& arguments, const std::string& input = "") {
    return support::run(catalogue(), arguments, input);
}

std::vector<const patterns::Lesson*> lessons() {
    std::vector<const patterns::Lesson*> result;
    for (const auto& category : catalogue()) {
        for (const auto& lesson : category.lessons) result.push_back(&lesson);
    }
    return result;
}

std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> lines = patterns::text::split(text, '\n');
    EXPECT_EQ(lines.back(), "") << "the last line has no end";
    lines.pop_back();
    return lines;
}

TEST(ProgramTest, KnowsAll23Patterns) {
    std::vector<std::string> names;
    for (const patterns::Lesson* lesson : lessons()) names.push_back(lesson->name);
    EXPECT_EQ(names, (std::vector<std::string>{
                         "chain-of-responsibility", "command", "interpreter", "iterator", "mediator", "memento",
                         "observer", "state", "strategy", "template-method", "visitor", "abstract-factory", "builder",
                         "factory-method", "prototype", "singleton", "adapter", "bridge", "composite", "decorator",
                         "facade", "flyweight", "proxy"}));
    EXPECT_EQ(lines_of(run({"list"}).out).size(), 23U);
}

TEST(ProgramTest, ExplanationsKeepTheirForm) {
    for (const patterns::Lesson* lesson : lessons()) {
        const auto result = run({"show", lesson->name});
        EXPECT_EQ(result.status, 0);
        const auto lines = lines_of(result.out);
        EXPECT_GE(lines.size(), 15U) << lesson->name;
        EXPECT_LE(lines.size(), 40U) << lesson->name;
        for (const std::string& line : lines) {
            EXPECT_LE(patterns::text::length(line), 80U) << lesson->name << ": " << line;
            EXPECT_TRUE(line.empty() || line.back() != ' ') << lesson->name << ": " << line;
        }
        for (const char* part : {"\nWithout the pattern\n", "\nWho takes part\n", "\nWhen to use it\n",
                                 "\nWhen not to use it\n", "\nIn modern C++\n", "\nRelated: ", "\nSource:  "}) {
            EXPECT_TRUE(contains(result.out, part)) << lesson->name << part;
        }
        EXPECT_TRUE(contains(result.out, "Try it:  patterns run " + lesson->name + '\n'));
    }
    for (const auto& line : lines_of(run({"list"}).out)) EXPECT_LE(line.size(), 110U);
}

TEST(ProgramTest, RelatedPatternsExist) {
    std::set<std::string> titles;
    for (const patterns::Lesson* lesson : lessons()) titles.insert(lesson->title);
    for (const patterns::Lesson* lesson : lessons()) {
        for (std::string name : patterns::text::split(lesson->explanation.related, ',')) {
            if (name.front() == ' ') name.erase(0, 1);
            EXPECT_EQ(titles.count(name), 1U) << lesson->name << ": " << name;
            EXPECT_NE(name, lesson->title);
        }
    }
}

TEST(ProgramTest, UniqueBeginningsAndOtherSpellings) {
    EXPECT_EQ(run({"run", "obs"}).out, run({"run", "observer"}).out);
    EXPECT_EQ(run({"run", "Template Method"}).out, run({"run", "template-method"}).out);
    EXPECT_EQ(run({"run", "CHAIN_OF"}).out, run({"run", "chain-of-responsibility"}).out);
    EXPECT_TRUE(contains(run({"run", "comp"}).out, "work 14 h, duration 11 h"));
    EXPECT_EQ(run({"run", "s"}).err, "patterns: \"s\" is not unique: state, strategy, singleton\n");
    EXPECT_TRUE(contains(run({"run", "obsever"}).err, "did you mean observer?"));
    EXPECT_TRUE(contains(run({"run", "fasade"}).err, "did you mean facade?"));
    EXPECT_TRUE(contains(run({"run", "decorater"}).err, "did you mean decorator?"));
}

TEST(ProgramTest, HelpNamesEveryOption) {
    for (const patterns::Lesson* lesson : lessons()) {
        const auto result = run({"run", lesson->name, "--help"});
        EXPECT_EQ(result.status, 0);
        for (const patterns::Option& option : lesson->options) {
            EXPECT_TRUE(contains(result.out, "  --" + option.name)) << lesson->name << " --" << option.name;
        }
        for (const std::string& line : lines_of(result.out)) EXPECT_LE(patterns::text::length(line), 100U) << line;
    }
}

/// Without the lines of the trace, the output is the one without --trace.
TEST(ProgramTest, TheTraceOnlyAddsLines) {
    for (const patterns::Lesson* lesson : lessons()) {
        const std::string plain = run({"run", lesson->name}).out;
        const auto traced = run({"run", lesson->name, "--trace"});
        EXPECT_EQ(traced.status, 0);
        std::string rest;
        int steps = 0;
        for (const std::string& line : lines_of(traced.out)) {
            // Other lines could begin with ~ as well, but a trace always has a space after it.
            if (line.compare(0, 2, "~ ") == 0) {
                ++steps;
            } else {
                rest += line + '\n';
            }
        }
        EXPECT_EQ(rest, plain) << lesson->name;
        EXPECT_GT(steps, 0) << lesson->name;
        EXPECT_EQ(run({"run", lesson->name, "--trace"}).out, traced.out) << lesson->name;
        EXPECT_FALSE(contains(traced.out, "0x")) << lesson->name;  // no addresses
    }
}

TEST(ProgramTest, RunAllIsTheSameTwice) {
    const auto first = run({"run", "--all"});
    EXPECT_EQ(first.status, 0);
    EXPECT_EQ(first.err, "");
    EXPECT_EQ(run({"run", "--all"}).out, first.out);
    for (const patterns::Lesson* lesson : lessons()) {
        const std::string alone = run({"run", lesson->name}).out;
        EXPECT_TRUE(contains(first.out, "=\n" + alone)) << lesson->name;
    }
}

/// Each kind of answer is allowed, but no crash, no empty message and no mixture of an answer and a usage error.
void check(const std::vector<std::string>& arguments, const std::string& input, const std::string& what) {
    const auto result = run(arguments, input);
    ASSERT_GE(result.status, 0) << what;
    ASSERT_LE(result.status, 2) << what;
    if (result.status == 0) {
        EXPECT_EQ(result.err, "") << what;
    } else {
        EXPECT_EQ(result.err.compare(0, 10, "patterns: "), 0) << what;
        EXPECT_EQ(std::count(result.err.begin(), result.err.end(), '\n'), 1) << what;
        EXPECT_LT(result.err.size(), 1000U) << what;
        for (const char c : result.err) EXPECT_TRUE(c == '\n' || static_cast<unsigned char>(c) >= 0x20) << what;
    }
    if (result.status == 2) {
        EXPECT_EQ(result.out, "") << what;
    }
}

std::vector<std::pair<std::string, std::string>> hostile_texts() {
    std::string every_byte;
    for (int c = 0; c < 256; ++c) every_byte += static_cast<char>(c);
    std::string words;
    while (words.size() < 1'000'000) words += "ab c ";
    return {
        {"empty", ""},
        {"space", " "},
        {"zero byte", std::string(1, '\0')},
        {"every byte", every_byte},
        {"invalid UTF-8", "\xff\xfe\xc3\x28\xed\xa0\x80"},
        {"1 MB of one letter", std::string(1'000'000, 'x')},
        {"1 MB of words", words},
        {"1 MB of line ends", std::string(1'000'000, '\n')},
        {"1 MB of commas", std::string(1'000'000, ',')},
        {"1 MB of parentheses", std::string(1'000'000, '(')},
        {"1 MB of digits", std::string(1'000'000, '9')},
        {"1 MB of invalid bytes", std::string(1'000'000, '\xff')},
        {"one long line and many short ones", std::string(500'000, 'x') + std::string(500'000, '\n')},
        {"a number that is too large", "99999999999999999999"},
        {"a negative number", "-1"},
        {"a number and more", "12x"},
        {"an option", "--help"},
        {"a format", "%s%n%d"},
    };
}

TEST(ProgramTest, HostileValuesForAllOptions) {
    for (const patterns::Lesson* lesson : lessons()) {
        for (const patterns::Option& option : lesson->options) {
            if (option.placeholder.empty()) continue;
            for (const auto& [name, text] : hostile_texts()) {
                if (text == "--help") continue;  // would print the help
                check({"run", lesson->name, "--" + option.name + "=" + text}, "",
                      lesson->name + " --" + option.name + " with " + name);
            }
        }
    }
}

TEST(ProgramTest, HostileNamesAndCommands) {
    for (const auto& [name, text] : hostile_texts()) {
        for (const std::vector<std::string>& arguments : std::vector<std::vector<std::string>>{
                 {text}, {"list", text}, {"show", text}, {"run", text}, {"run", "state", text}, {"run", "--all", text}}) {
            check(arguments, "", name);
        }
    }
}

TEST(ProgramTest, HostileScripts) {
    for (const auto& [name, text] : hostile_texts()) {
        check({"run", "command", "--script", "-"}, text, name);
        check({"run", "command", "--script", "-"}, "seat 1 " + text + "\nshow\nundo\n", "seat " + name);
    }
}

TEST(ProgramTest, RandomTextsFromTheRightAlphabet) {
    std::mt19937 random(11);
    const auto text = [&random](const std::string& alphabet, std::size_t longest) {
        std::string result;
        for (std::size_t i = random() % (longest + 1); i > 0; --i) result += alphabet[random() % alphabet.size()];
        return result;
    };
    const auto words = [&random](const std::vector<std::string>& known, std::size_t most) {
        std::string result;
        for (std::size_t i = random() % (most + 1); i > 0; --i) result += known[random() % known.size()];
        return result;
    };
    for (int round = 0; round < 3000; ++round) {
        const std::string data = text("ab,,,;;\n .-+e0159", 30);
        check({"run", "facade", "--data=" + data}, "", data);
        const std::string plan = words({"a", "b 1", "c 25", " ", "[", "[", "]", "]", "{", "}", ",", ","}, 12);
        check({"run", "composite", "--plan=" + plan}, "", plan);
        const std::string melody = words({"c", "g", "#", "4", "8", ":2", ":", " ", " ", " "}, 12);
        check({"run", "flyweight", "--melody=" + melody}, "", melody);
        const std::string till = words({"4", "1", "25", "0", "x", "x", "x3", ",", ","}, 10);
        check({"run", "strategy", "--till=" + till}, "", till);
        const std::string stock = words({"3", "20", "+", "-", "-", ",", ","}, 10);
        check({"run", "observer", "--book=" + stock}, "", stock);
        const std::string steps = words({"engine", "wagon", " 5", " 66", " ", ",", ",", ","}, 8);
        check({"run", "builder", "--steps=" + steps}, "", steps);
        const std::string dice = words({"2", "1", "d6", "2d4", "d", "best ", "worst ", "of ", "hit", " ", " ", "+", "-", "*",
                                        "(", ")"}, 14);
        check({"run", "interpreter", "--let", "hit=1d20", "--throw=" + dice, "--at-least", "3", "--list"}, "", dice);
        check({"run", "interpreter", "--let=a=" + dice}, "", dice);
        const std::string stages = words({"shift", "clamp", "smooth", "round", "changes", " ", " ", " 3", " -4", "0..9", "..",
                                          ",", ","}, 12);
        check({"run", "decorator", "--stages=" + stages}, "", stages);
        const std::string levels = words({"1", "25", "-", "-", ",", ",", ",", " "}, 12);
        check({"run", "decorator", "--levels=" + levels}, "", levels);
        const std::string switches = words({"oven", "car", "kettle", " on", " off", " on,", " off,", ",", " "}, 10);
        check({"run", "mediator", "--switch=" + switches}, "", switches);
        const std::string events = words({"coin", "push", "failure", "repair", ",", ",", ","}, 8);
        check({"run", "state", "--events=" + events}, "", events);
        const std::string script = words({"seat ", "free ", "swap ", "undo", "redo", "party", "end", "show", "1 ", "2 ", "9 ",
                                          "Anna", "Ben", "\n", "\n", "\n", "\n"}, 30);
        check({"run", "command", "--script", "-"}, script, script);
    }
}

}  // namespace
