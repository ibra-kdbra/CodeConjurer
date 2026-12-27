// Tokens, syntax errors, automatic semicolons and the printed tree.
#include "support.h"

#include "base/fault.h"
#include "syntax/token.h"

#include <gtest/gtest.h>

namespace jsteps::testing {
namespace {

std::string tokensOf(const std::string& text) {
    const SourceText source("test.js", text);
    Budget budget;
    TextTable texts(budget);
    const TokenList list = readTokens(source, texts, budget);
    return printed(printTokens, source, list) + (list.problem.empty() ? "" : "! " + list.problem + "\n");
}

std::string treeOf(const std::string& text) {
    return printed(printTree, *parseProgram(std::make_shared<const SourceText>("test.js", text)));
}

// "LINE:COLUMN: text" of the syntax error, or nothing if the program is valid.
std::string errorOf(const std::string& text) {
    const Outcome outcome = run("", Route::Interpreter);
    EXPECT_EQ(outcome.status, 0);
    try {
        parseProgram(std::make_shared<const SourceText>("test.js", text));
    } catch (const SyntaxFault& error) {
        return std::to_string(error.at().line) + ":" + std::to_string(error.at().column) + ": " + error.what();
    }
    return "";
}

struct Faulty {
    const char* text;
    const char* error;
};

class RefusedProgram : public ::testing::TestWithParam<Faulty> {};

TEST_P(RefusedProgram, IsReportedBeforeAnythingRuns) {
    EXPECT_EQ(errorOf(GetParam().text), GetParam().error) << GetParam().text;
    const Outcome outcome = runEverywhere(std::string("console.log('ran');") + GetParam().text);
    EXPECT_EQ(outcome.status, 3);
    EXPECT_EQ(outcome.output, "");
    EXPECT_NE(outcome.messages.find("SyntaxError: "), std::string::npos);
}

INSTANTIATE_TEST_SUITE_P(Rules, RefusedProgram, ::testing::ValuesIn(std::vector<Faulty>{
    {"let a; let a;", "1:12: 'a' has already been declared"},
    {"var x; let x;", "1:12: 'x' has already been declared"},
    {"let x; { var x; }", "1:14: 'x' has already been declared"},
    {"{ let x; { var x; } }", "1:16: 'x' has already been declared"},
    {"{ { var x; } let x; }", "1:18: 'x' has already been declared"},
    {"{ { var x; } { var x; { var x; } let x; } }", "1:38: 'x' has already been declared"},
    {"{ { { var x; } } { let x; { { var x; } } } }", "1:35: 'x' has already been declared"},
    {"for (const x of []) { var x; }", "1:27: 'x' has already been declared"},
    {"try {} catch ([x]) { var x; }", "1:26: 'x' has already been declared"},
    {"try {} catch ([x]) { let x; }", "1:26: 'x' has already been declared"},
    {"try {} catch ([x]) { function x() {} }", "1:31: 'x' has already been declared"},
    {"const c;", "1:8: a constant needs a value"},
    {"break;", "1:1: 'break' outside of a loop or switch"},
    {"continue;", "1:1: 'continue' outside of a loop"},
    {"while (1) { function f() { break; } }", "1:28: 'break' outside of a loop or switch"},
    {"x: x: 1;", "1:4: the label 'x' is already in use here"},
    {"x: { continue x; }", "1:15: 'continue' needs the label of a loop"},
    {"while (1) { break y; }", "1:19: there is no label 'y' around this statement"},
    {"return 5;", "1:1: 'return' outside of a function"},
    {"1 = 2;", "1:1: only a variable, a property or a pattern can be assigned"},
    {"a + b = 3;", "1:1: only a variable, a property or a pattern can be assigned"},
    {"f() = 1;", "1:1: only a variable, a property or a pattern can be assigned"},
    {"a?.b = 1;", "1:1: only a variable, a property or a pattern can be assigned"},
    {"1++;", "1:1: only a variable, a property or a pattern can be assigned"},
    {"if (1) let a = 1;", "1:8: 'let' cannot be used here; put it into braces"},
    {"while (1) function f() {}", "1:11: a function cannot be declared here; put it into braces"},
    {"function f(a, a) {}", "1:15: 'a' has already been declared"},
    {"function f(a) { let a; }", "1:21: 'a' has already been declared"},
    {"var let = 1;", "1:5: 'let' is a reserved word and cannot be used as a name"},
    {"var eval = 1;", "1:5: 'eval' cannot be declared or assigned"},
    {"arguments = 1;", "1:1: 'arguments' cannot be declared or assigned"},
    {"var x; delete x;", "1:15: a variable cannot be deleted"},
    {"-1 ** 2;", "1:1: the left side of '**' needs parentheses because of the operator before it"},
    {"a ?? b || c;", "1:6: '?\?' together with '&&' or '||' needs parentheses"},
    {"a && b ?? c;", "1:1: '?\?' together with '&&' or '||' needs parentheses"},
    {"var a; }", "1:8: unexpected '}'"},
    {"if (1) {", "1:9: the '{' in line 1, column 8 is never closed"},
    {"f(1", "1:4: expected ',' or ')' but found the end of the program"},
    {"(1", "1:3: expected ')' but found the end of the program"},
    {"var 5;", "1:5: expected a name but found a number"},
    {"var a = ;", "1:9: unexpected ';'"},
    {"var a =", "1:8: unexpected end of the program"},
    {"function (a) {}", "1:10: expected a name but found '('"},
    {"function f(a b) {}", "1:14: expected ',' but found the name 'b'"},
    {"function f(...a, b) {}", "1:16: the parameter with ... has to be the last one"},
    {"var a = 1 2;", "1:11: unexpected number"},
    {"a b", "1:3: unexpected name 'b'"},
    {"else {}", "1:1: 'else' without 'if'"},
    {"try {}", "1:7: expected 'catch' or 'finally' but found the end of the program"},
    {"switch (1) { default: default: }", "1:23: there can be only one 'default' in a switch"},
    {"throw\n1;", "1:1: the value to throw has to start in the same line"},
    {"({ a = 1 });", "1:6: a default value is only allowed in a pattern"},
    {"let [a];", "1:8: a pattern needs a value"},
    {"[...a, b] = c;", "1:2: the element with ... has to be the last one"},
    {"var async; for (async of [1]);", "1:17: 'async' in front of 'of' has to stand between parentheses"},
    {"a\n=> 1;", "2:1: there cannot be a line end before '=>'"},
    {"\"abc", "1:1: this string is never closed"},
    {"'a\nb'", "1:1: this string is never closed"},
    {"'\\u12'", "1:2: this escape needs 4 hexadecimal digits"},
    {"'\\u{110000}'", "1:2: there is no such code point"},
    {"'\\01'", "1:2: octal escapes are not allowed"},
    {"`a${1", "1:6: expected '}' but found the end of the program"},
    {"`a", "1:1: this template is never closed"},
    {"/* x", "1:1: this comment is never closed"},
    {"3in x;", "1:2: a letter or digit cannot follow directly after a number"},
    {"12ab;", "1:3: a letter or digit cannot follow directly after a number"},
    {"0x;", "1:1: digits are missing in this number"},
    {"0b12;", "1:4: a letter or digit cannot follow directly after a number"},
    {"1__0;", "1:2: a separator has to stand between two digits"},
    {"1e;", "1:1: the exponent of this number has no digits"},
    {"010;", "1:1: a number cannot start with an additional zero"},
    {"@", "1:1: unexpected character '@'"},
    {"a\\u0062;", "1:2: escapes in names are not supported"},
    {"var \xC3;", "1:5: the text is not valid UTF-8"},
    {"'\xED\xA0\x80'", "1:2: the text is not valid UTF-8"},
}));

INSTANTIATE_TEST_SUITE_P(MissingFeatures, RefusedProgram, ::testing::ValuesIn(std::vector<Faulty>{
    {"class A {}", "1:1: classes are not supported"},
    {"import x from 'y';", "1:1: modules are not supported"},
    {"export let a;", "1:1: modules are not supported"},
    {"with (a) {}", "1:1: the statement 'with' is not supported"},
    {"function* g() {}", "1:9: generators are not supported"},
    {"async function f() {}", "1:1: async functions are not supported"},
    {"/ab+/.test(x);", "1:1: regular expressions are not supported"},
    {"x = 10n;", "1:5: BigInt is not supported"},
    {"x = { get a() {} };", "1:7: getters and setters are not supported"},
    {"new.target;", "1:4: 'new.target' is not supported"},
    {"f`a`;", "1:2: tagged templates are not supported"},
    {"x.#y;", "1:3: private names are not supported"},
    {"x.__proto__;", "1:3: '__proto__' is not supported; use Object.getPrototypeOf and Object.create"},
    {"x['__proto__'];", "1:3: '__proto__' is not supported; use Object.getPrototypeOf and Object.create"},
    {"x = { '__proto__': 1 };", "1:7: '__proto__' is not supported; use Object.getPrototypeOf and Object.create"},
    {"let { __proto__: x } = {};", "1:7: '__proto__' is not supported; use Object.getPrototypeOf and Object.create"},
    {"var { a, '__proto__': x } = {};", "1:10: '__proto__' is not supported; use Object.getPrototypeOf and Object.create"},
    {"(({ __proto__ }) => 1);", "1:5: '__proto__' is not supported; use Object.getPrototypeOf and Object.create"},
    {"({ __proto__ } = {});", "1:4: '__proto__' is not supported; use Object.getPrototypeOf and Object.create"},
    {"typeof async function () {};", "1:8: async functions are not supported"},
    {"new Map();", "1:5: 'Map' is not supported"},
    {"eval('1');", "1:1: 'eval' is not supported"},
    {"typeof Symbol;", "1:8: 'Symbol' is not supported"},
    {"new Date();", "1:5: 'Date' is only supported in the form Date.now()"},
}));

TEST(Syntax, AcceptsWhatLooksLikeAnError) {
    for (const char* text : {
             "", ";", "// only a comment", "/* a */", "#!/bin/run\nvar a;", "\xEF\xBB\xBFvar a;", "<!--", "var int, char, sizeof;",
             "var async, of, get, set, from, as;", "({ if: 1, class: 2 }).default;", "a = b\n++c", "a: { break a; }",
             "a: while (1) { b: while (1) { continue a; } }", "for (var i = 0, j = 1; ; ) break;", "for (;;) break",
             "for ((async) of a);", "for (async in a);", "for (async.of of a);", "for (async = 1; ; ) break;",
             "var x; var x; function f(x) { var x; }", "{ { var x; } { var x; } } var x;",
             "try {} catch (x) { var x; { var x; } }", "{ let x; () => { var x; } }", "{ function f() {} } function f() {}", "let f; { let f; { var g; } }",
             "x = y => ({})", "x = (y) => {}", "x = ({ a: [b = 1] }) => b", "({ a: b = 1, ...c } = d)", "a?.[0]?.(1)?.b",
             "do ; while (0) x", "if (a) ; else ;", "switch (a) {}", "try {} catch {}", "a = b ? c : d ? e : f",
             "(-1) ** 2", "(a ?? b) || c", "x = `a${`b${1}`}`", "'\\\r\n'", "x = 1_000.5e1", "5..toFixed()", "new a.b.c",
             "new (f())()", "a\n/b/c", "var \xC3\xA4 = 1;", "typeof typeof void - + ~ !1", "debugger",
         }) {
        const std::string error = errorOf(text);
        EXPECT_TRUE(error.empty() || std::string(text) == "<!--") << text << ": " << error;
    }
    EXPECT_EQ(errorOf("<!--"), "1:1: unexpected '<'");
}

TEST(Syntax, FollowsTheRulesForMissingSemicolons) {
    EXPECT_EQ(outputOf("var a = 1\nvar b = 2\nconsole.log(a, b)"), "1 2\n");
    EXPECT_EQ(outputOf("var a = 1; { a = 2 } console.log(a)"), "2\n");
    EXPECT_EQ(outputOf("function f() { return\n5 } console.log(f())"), "undefined\n");
    EXPECT_EQ(outputOf("var a = 1, b = 2; a\n++b; console.log(a, b)"), "1 3\n");
    EXPECT_EQ(outputOf("a: for (;;) { for (;;) { break\na } break } console.log('out')\nvar a"), "out\n");
    EXPECT_EQ(outputOf("var i = 0; do i++; while (i < 5) console.log(i)"), "5\n");
    // No semicolon is added where the next line can go on.
    EXPECT_EQ(outputOf("var f = x => x, a = f\n(7)\nconsole.log(a)"), "7\n");
    EXPECT_EQ(outputOf("var a = 6\n/ 2 / 3\nconsole.log(a)"), "1\n");
    EXPECT_EQ(errorOf("for (a; b\n) c;"), "2:1: expected ';' but found ')'");
    EXPECT_EQ(errorOf("var a = 1 var b"), "1:11: unexpected 'var'");
    EXPECT_EQ(errorOf("if (a)\n"), "2:1: unexpected end of the program");
}

TEST(Syntax, CountsLinesAndColumns) {
    EXPECT_EQ(errorOf("a;\nb;\n  @"), "3:3: unexpected character '@'");
    EXPECT_EQ(errorOf("a;\r\nb;\r\n@"), "3:1: unexpected character '@'");
    EXPECT_EQ(errorOf("a;\rb;\r@"), "3:1: unexpected character '@'");
    EXPECT_EQ(errorOf("a;\xE2\x80\xA8 b;\xE2\x80\xA9@"), "3:1: unexpected character '@'");
    EXPECT_EQ(errorOf("'\\\n\\\n' @"), "3:3: unexpected character '@'");
    EXPECT_EQ(errorOf("`\n\n` @"), "3:3: unexpected character '@'");
    EXPECT_EQ(errorOf("/*\n*/ @"), "2:4: unexpected character '@'");
    // Columns count characters, not bytes or units.
    EXPECT_EQ(errorOf("'\xC3\xA4\xF0\x9F\x98\x80' @"), "1:6: unexpected character '@'");
    EXPECT_EQ(errorOf(std::string("a;\0b", 4)), "1:3: unexpected character U+0000");
}

TEST(Tokens, AreShownWithTheirValue) {
    EXPECT_EQ(tokensOf("let a_$1 = 0x1F + 1.50;\n'it\\'s\\n' `a\n${b}c` /*x*/ ... 1"),
              "1:1     keyword    \"let\"\n"
              "1:5     name       \"a_$1\"\n"
              "1:10    punctuator \"=\"\n"
              "1:12    number     \"0x1F\"  = 31\n"
              "1:17    punctuator \"+\"\n"
              "1:19    number     \"1.50\"  = 1.5\n"
              "1:23    punctuator \";\"\n"
              "2:1     string     \"'it\\\\'s\\\\n'\"  = \"it's\\n\"\n"
              "2:11    template   \"`a\\n${\"  = \"a\\n\"\n"
              "3:3     name       \"b\"\n"
              "3:4     template   \"}c`\"  = \"c\"\n"
              "3:14    punctuator \"...\"\n"
              "3:18    number     \"1\"\n"
              "3:19    end\n");
}

TEST(Tokens, ReadTheLongestOperator) {
    std::string all;
    for (const char* line : {">>>= >>> >>= >> >= >", "**= ** *= *", "?\?= ?? ?. ?", "&&= && &= &", "||= || |= |",
                             "=== == => =", "!== != !", "<<= << <= <", "++ += +", "-- -= -", "... ."}) {
        all += std::string(line) + "\n";
    }
    const std::string shown = tokensOf(all);
    std::size_t count = 0;
    for (std::size_t at = 0; (at = shown.find("punctuator", at)) != std::string::npos; ++at) {
        ++count;
    }
    EXPECT_EQ(count, 6u + 4 + 4 + 4 + 4 + 4 + 3 + 4 + 3 + 3 + 2) << shown;
    // `?.` followed by a digit is the conditional operator.
    EXPECT_EQ(outputOf("console.log(true?.5:1)"), "0.5\n");
}

TEST(Tokens, StopAtAFault) {
    EXPECT_EQ(tokensOf("a 'b"), "1:1     name       \"a\"\n1:3     end\n! this string is never closed\n");
}

TEST(Tree, ShowsRolesAndPositions) {
    EXPECT_EQ(treeOf("if (a < 1) b(2); else c.d = -x;"), readWholeFile(std::string(JSTEPS_TEST_DATA) + "/tree.txt"));
}

TEST(Tree, IsWrittenAsJson) {
    const auto tree = parseProgram(std::make_shared<const SourceText>("test.js", "a = 'x';"));
    EXPECT_EQ(printed(printTreeAsJson, *tree), readWholeFile(std::string(JSTEPS_TEST_DATA) + "/tree.json"));
}

}  // namespace
}  // namespace jsteps::testing
