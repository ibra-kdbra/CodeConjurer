// Damaged input of every kind. Only the documented results may occur; crashes
// and wrong memory accesses show up in the runs with sanitizers.
#include "generator.h"
#include "support.h"

#include "syntax/token.h"

#include <gtest/gtest.h>

namespace jsteps::testing {
namespace {

// Small limits, because a damaged program can turn into an endless one.
RunOptions tight() {
    RunOptions options;
    options.maxSteps = 20000;
    options.maxMemory = std::size_t{32} << 20;
    options.maxCallDepth = 200;
    return options;
}

using Runner = Outcome (*)(const std::string& text);

Outcome asSource(const std::string& text) {
    const Outcome walked = run(text, Route::Interpreter, tight());
    const Outcome executed = run(text, Route::Machine, tight());
    // Steps and memory are counted in another way by each engine, everything
    // else must be the same.
    if (walked.status != 4 && executed.status != 4) {
        EXPECT_TRUE(walked == executed) << text << "\n" << walked << "\n" << executed;
    }
    return executed;
}
Outcome asAssembly(const std::string& text) { return runAssembly(text, tight()); }
Outcome asBinary(const std::string& text) { return runBinary(text, tight()); }

void check(Runner runner, const std::string& text) {
    const Outcome outcome = runner(text);
    const bool known = outcome.status == 0 || outcome.status == 1 || outcome.status == 3 || outcome.status == 4;
    EXPECT_TRUE(known) << outcome;
    if (outcome.status == 3) {
        EXPECT_EQ(outcome.output, "");
        EXPECT_NE(outcome.messages.find("Error: "), std::string::npos) << outcome;
    }
}

// Cuts the text off everywhere and damages single bytes.
void damage(Runner runner, const std::string& text, std::uint64_t seed, std::size_t step) {
    Random random(seed);
    for (std::size_t at = 0; at < text.size(); at += 1 + random.below(static_cast<std::uint32_t>(step))) {
        check(runner, text.substr(0, at));
        std::string changed = text;
        changed.erase(at, 1);
        check(runner, changed);
        changed = text;
        changed.insert(at, 1, text[at]);
        check(runner, changed);
        changed = text;
        changed[at] = static_cast<char>(random.below(256));
        check(runner, changed);
        changed[at] = static_cast<char>(text[at] ^ (1 << random.below(8)));
        check(runner, changed);
    }
}

constexpr const char* kProgram = R"js(let s = 'a\n\u{41}', n = 0x1F;
const o = { a: [1, , 2], b() { return this.a.length; }, ...null };
function f(x, y = 2, ...z) { return x ? y + z.length : f(1); }
rows: for (let i = 0; i < 2; i++) for (const [k, v = 1] of [[i], 'ab'])
  { try { if (k === 'a') continue rows; n += f(k, ...[1, 2]); } catch ({ message }) { throw 1 } finally { s += `${k}|${v}`; } }
switch (n) { case 1: break; default: var w = n ?? 1; }
do { n--; } while (n > 5 && !(n % 7 == 0))
console.log(s, n, o?.b?.(), w, typeof q, [3, 1].sort((a, b) => a - b), delete o.a);
)js";

TEST(Damaged, SourceEndsWithADocumentedStatus) {
    ASSERT_EQ(asSource(kProgram).status, 0) << asSource(kProgram);
    damage(asSource, kProgram, 1, JSTEPS_SLOW_BUILD ? 8 : 2);
}

TEST(Damaged, AssemblyEndsWithADocumentedStatus) {
    damage(asAssembly, assemblyOf(kProgram), 2, JSTEPS_SLOW_BUILD ? 40 : 6);
}

TEST(Damaged, BinaryEndsWithADocumentedStatus) {
    damage(asBinary, binaryOf(kProgram), 3, JSTEPS_SLOW_BUILD ? 30 : 4);
    // Whole numbers of 32 bits with extreme values.
    const std::string good = binaryOf(kProgram);
    Random random(4);
    for (int i = 0; i < (JSTEPS_SLOW_BUILD ? 1500 : 10000); ++i) {
        std::string changed = good;
        for (std::uint32_t times = 1 + random.below(3); times > 0; --times) {
            const std::uint32_t at = 8 + random.below(static_cast<std::uint32_t>(good.size()) - 12);
            const std::uint32_t value = random.chance(30)   ? 0xFFFFFFFF - random.below(3)
                                        : random.chance(30) ? 0x80000000 + random.below(30)
                                                            : random.below(70);
            for (int byte = 0; byte < 4; ++byte) {
                changed[at + static_cast<std::size_t>(byte)] = static_cast<char>(value >> (8 * byte));
            }
        }
        check(asBinary, changed);
    }
}

// The examples of the tests, cut off behind every byte.
TEST(Damaged, ExamplesMayEndAnywhere) {
    const auto cutOff = [](Runner runner, const std::string& text, std::size_t step) {
        for (std::size_t size = 0; size < text.size(); size += step) {
            check(runner, text.substr(0, size));
        }
    };
    for (const std::string& file : programFiles()) {
        if (file.find("basic_") != std::string::npos) {
            const std::string text = readWholeFile(file + ".js");
            cutOff(asSource, text, JSTEPS_SLOW_BUILD ? 7 : 1);
            cutOff(asAssembly, assemblyOf(text), JSTEPS_SLOW_BUILD ? 101 : 5);
            cutOff(asBinary, binaryOf(text), JSTEPS_SLOW_BUILD ? 29 : 1);
        }
    }
}

// Changes operands of a valid program, which mostly passes the check then.
TEST(Damaged, OperandsAreHarmless) {
    const std::string good = assemblyOf(kProgram);
    std::vector<std::size_t> places;  // of the numbers behind r, c and f
    for (std::size_t at = 1; at + 1 < good.size(); ++at) {
        if (good[at] >= '0' && good[at] <= '9' && good[at - 1] == ' ') {
            places.push_back(at);
        } else if (good[at] >= '0' && good[at] <= '9' && (good[at - 1] == 'r' || good[at - 1] == 'c' || good[at - 1] == 'f' || good[at - 1] == 'L')) {
            places.push_back(at);
        }
    }
    Random random(5);
    int passed = 0;
    for (int i = 0; i < (JSTEPS_SLOW_BUILD ? 1000 : 5000); ++i) {
        std::string changed = good;
        for (std::uint32_t times = 1 + random.below(4); times > 0; --times) {
            changed[random.of(places)] = static_cast<char>('0' + random.below(10));
        }
        const Outcome outcome = asAssembly(changed);
        EXPECT_TRUE(outcome.status <= 4 && outcome.status != 2) << outcome;
        passed += outcome.status != 3 ? 1 : 0;
    }
    EXPECT_GT(passed, 300);  // otherwise this test would look at nothing
}

TEST(Random, TokensEndWithADocumentedStatus) {
    static const std::vector<std::string> kTokens = {
        "a", "b", "f", "1", "0.5", "'s'", "`t`", "`${", "}`", "\n", ";", ",", "(", ")", "{", "}", "[", "]", ".", "?.", "...",
        "=", "+=", "=>", "+", "-", "++", "--", "*", "**", "/", "%", "<", "==", "===", "&&", "||", "??", "?", ":", "!", "~",
        "var", "let", "const", "function", "return", "if", "else", "while", "do", "for", "of", "in", "break", "continue",
        "switch", "case", "default", "try", "catch", "finally", "throw", "new", "delete", "typeof", "void", "this", "null",
        "true", "instanceof", "arguments", "get", "async", "console.log", "class", "import", "yield", "await",
    };
    Random random(6);
    for (int i = 0; i < (JSTEPS_SLOW_BUILD ? 1000 : 4000); ++i) {
        std::string text;
        for (std::uint32_t count = 1 + random.below(12); count > 0; --count) {
            text += random.of(kTokens) + " ";
        }
        check(asSource, text);
    }
}

TEST(Random, BytesEndWithADocumentedStatus) {
    Random random(7);
    for (int i = 0; i < (JSTEPS_SLOW_BUILD ? 300 : 2000); ++i) {
        std::string text;
        for (std::uint32_t count = random.below(40); count > 0; --count) {
            text += static_cast<char>(random.chance(70) ? 32 + random.below(95) : random.below(256));
        }
        check(asSource, text);
        check(asAssembly, "function f0\n" + text);
        check(asBinary, text);
        check(asBinary, std::string("JSTEPS\x1A\x01\x00\x00\x00\x00", 12) + text);
    }
}

TEST(Random, ValidProgramsAgreeInAllWays) {
    const char* wanted = std::getenv("JSTEPS_RANDOM_PROGRAMS");
    const int count = wanted != nullptr ? std::atoi(wanted) : JSTEPS_SLOW_BUILD ? 40 : 120;
    const char* first = std::getenv("JSTEPS_RANDOM_SEED");
    const std::uint64_t seed = first != nullptr ? std::strtoull(first, nullptr, 10) : 1;
    for (int i = 0; i < count; ++i) {
        const std::uint64_t own = seed + static_cast<std::uint64_t>(i);
        const std::string text = ProgramGenerator(own).make();
        const Outcome outcome = runEverywhere(text);
        // Constant collection is slow, so only the first steps are compared.
        RunOptions options;
        options.maxSteps = JSTEPS_SLOW_BUILD ? 300 : 1000;
        for (const Route route : {Route::Interpreter, Route::Machine}) {
            options.collectAlways = false;
            const Outcome usual = run(text, route, options);
            options.collectAlways = true;
            EXPECT_TRUE(run(text, route, options) == usual) << nameOf(route) << " with constant collection";
        }
        EXPECT_NE(outcome.status, 3) << outcome;
        if (HasFailure()) {
            const std::string path = "failing_program_" + std::to_string(own) + ".js";
            writeWholeFile(path, text);
            FAIL() << "the program with seed " << own << " is stored in " << path;
        }
    }
}

}  // namespace
}  // namespace jsteps::testing
