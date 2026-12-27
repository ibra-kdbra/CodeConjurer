// The meaning of programs and the text of messages.
#include "support.h"

#include <gtest/gtest.h>

namespace jsteps::testing {
namespace {

struct Sample {
    const char* text;
    const char* output;
};

class Behaviour : public ::testing::TestWithParam<Sample> {};

TEST_P(Behaviour, IsTheSameInAllWays) { EXPECT_EQ(outputOf(GetParam().text), GetParam().output) << GetParam().text; }

// Small programs of the kind that beginners write.
INSTANTIATE_TEST_SUITE_P(Classics, Behaviour, ::testing::ValuesIn(std::vector<Sample>{
    {"function pow(b, e) { if (e == 0) { return 1; } return b * pow(b, e - 1); } var p = pow(3, 7); console.log(p);",
     "2187\n"},
    {"var a = 1071; var b = 462; while (b > 0) { var t = a % b; a = b; b = t; } console.log(a);", "21\n"},
    {"var a = 1071; var b = 462; while (b != 0) { var t = a % b; a = b; b = t; } console.log(a);", "21\n"},
    {"function f() { return 1; } function g() { return 2; } console.log(f() + g());", "3\n"},
    {"function s(a, b) { return a - b; } function t(a, b) { return s(b, a); } var r = t(1, 5); console.log(r);",
     "4\n"},
    {"function f(n) { while (n > 0) { return 5; } return 6; } console.log(f(1), f(0));", "5 6\n"},
    {"function f(a, b) { return a && b; } function g(a, b) { return a || b; } console.log(f(5, 7), g(5, 7), f(0, 7));",
     "7 5 0\n"},
    {"console.log(3 > 2 > 1, 1 == 2 == 0, 1 < 2 < 3);", "false true true\n"},
    {"console.log((0 - 7) / 2, 7 / 2, -7 / 2);", "-3.5 3.5 -3.5\n"},
    {"if (1) { var z = 3; } z = z + 1; console.log(z);", "4\n"},
    {"if (0) { var w = 1; } else { var w = 2; } console.log(w);", "2\n"},
    {"var g = 5; function f() { return g; } g = 6; console.log(f());", "6\n"},
    {"console.log(early(2)); function early(n) { return n * 2; }", "4\n"},
    {"var a = 1", ""},
    // By the standard; node 22 gives b, c.
    {"console.log(Object.keys({ ...{}, c: 1, b: 2, c: 3 }).join());", "c,b\n"},
    // Other radixes have the shortest digits as well, and zeros behind them. The
    // expected digits were worked out with exact fractions in Python.
    {"console.log((1e21).toString(36), (1e25).toString(7), (-(2 ** 60)).toString(3), (-9007199254740994).toString(3));",
     "5v1j4f4ds7a000 305115115464104444000000000000 -21200101122222021102111220121120000000 -1121202011211211122211100012101121\n"},
    {"console.log((0.1).toString(3), (1 / 3).toString(2), (1e-7).toString(36), (-255.5).toString(16), (1 - 2 ** -53).toString(2));",
     "0.0022002200220022002200220022002201 0.010101010101010101010101010101010101010101010101010101 0.000061oezo085tj -ff.8 "
     "0.11111111111111111111111111111111111111111111111111111\n"},
    {"const most = Number.MAX_VALUE.toString(2), least = Number.MIN_VALUE.toString(2); "
     "console.log(most === '1'.repeat(53) + '0'.repeat(971), least === '0.' + '0'.repeat(1073) + '1', Number.MAX_VALUE.toString(3).length);",
     "true true 647\n"},
    // What is shown for special objects and keys.
    {"(function (a, b) { console.log(arguments, [arguments]); })(1, 'x'); (function () { console.log(arguments); })();",
     "[Arguments] { '0': 1, '1': 'x' } [ [Arguments] { '0': 1, '1': 'x' } ]\n[Arguments] {}\n"},
    {"console.log(JSON.parse('{\"__proto__\": 5, \"__proto\": 6}'));", "{ ['__proto__']: 5, __proto: 6 }\n"},
    {"function f() { return; } function g() {} console.log(f(), g());", "undefined undefined\n"},
    {"var t9000 = 1, f0 = 2, r1 = 3, c0 = 4, L1 = 5; console.log(t9000 + f0 + r1 + c0 + L1);", "15\n"},
    {"var a, b; if ((a = 5) > 3) { b = (a = a + 1) * 2; } console.log(a, b, (a = 1) + a);", "6 12 2\n"},
    {"function f(n) { return 1; } function f(n, m) { return 2; } console.log(f(1), f(1, 2));", "2 2\n"},
    {"var x = 'outer'; function f() { return x; } function g() { var x = 'inner'; return f(); } console.log(g());",
     "outer\n"},
    {"console.log(2147483648 - 1, -5 % 3, -1 < 0, 2147483647 + 1);", "2147483647 -2 true 2147483648\n"},
    {"var x = 1; { var x = 2; } console.log(x);", "2\n"},
    {"function f() { function g() { return n; } var n = 3; return g(); } console.log(f());", "3\n"},
}));

INSTANTIATE_TEST_SUITE_P(Details, Behaviour, ::testing::ValuesIn(std::vector<Sample>{
    // The key of a compound assignment is turned into a text once.
    {"let n = 0; const k = { toString() { n++; return 'a'; } }; const o = { a: 1 }; o[k]++; o[k] += 1; console.log(n, o.a);",
     "2 3\n"},
    // The value of a variable is taken before the right side changes it.
    {"let x = 1; console.log(x + (x = 5), x + x++, [x, x = 0, x].join());", "6 10 6,0,0\n"},
    {"let x = 1; const f = () => x = 10; x += f(); console.log(x);", "11\n"},
    {"let a = [1, 2], i = 0; a[i] = a[i = 1] + 5; console.log(a.join());", "7,2\n"},
    {"let [a, b] = [1, 2]; [a, b] = [b, a]; console.log(a, b);", "2 1\n"},
    // Closures of a loop see their own variable, also after `continue`.
    {"const f = []; for (let i = 0; i < 3; i++) { f.push(() => i++); if (i == 1) continue; i += 0; }"
     "console.log(f[0](), f[0](), f[1](), f[2]());", "0 1 1 2\n"},
    {"const f = []; for (let i = 0, n = 2; i < n; i++) f.push({ up: () => ++i, get: () => i });"
     "f[0].up(); console.log(f[0].get(), f[1].get());", "1 1\n"},
    {"const f = []; for (const k in { a: 1, b: 2 }) f.push(() => k); console.log(f[0]() + f[1]());", "ab\n"},
    {"const f = []; for (var i = 0; i < 2; i++) f.push(() => i); console.log(f[0]());", "2\n"},
    // Parameters with default values have a scope of their own.
    {"var x = 1; function f(a = () => x) { var x = 2; return a(); } console.log(f());", "1\n"},
    {"function f(a, b = a * 2, ...c) { return [a, b, c.length, arguments.length].join(); } console.log(f(1), f(1, 2, 3, 4), f.length);",
     "1,2,0,1 1,2,2,4 1\n"},
    {"console.log((function g(n) { return n ? g(n - 1) + 1 : 0; })(5), typeof g);", "5 undefined\n"},
    {"const o = { f() { return () => this.v; }, v: 7 }; console.log(o.f()(), (0, o.f).name);", "7 f\n"},
    {"console.log(((a, b) => a + b).length, (() => {}).name, (function () {}).name === '');", "2  true\n"},
    {"const s = 'x'; switch (s) { default: console.log('d'); case 'y': console.log('y'); break; case 'z': console.log('z'); }",
     "d\ny\n"},
    {"let log = ''; for (const x of [1, 2, 3]) { try { if (x == 2) continue; log += x; } finally { log += 'f'; } } console.log(log);",
     "1ff3f\n"},
    {"function f() { try { return 'a'; } finally { console.log('b'); } } console.log(f());", "b\na\n"},
    {"function f() { for (;;) { try { return 1; } finally { break; } } return 2; } console.log(f());", "2\n"},
    {"console.log([..."
     "'a\\u{1F600}'].length, Math.max(...[1, 5, 3]), [...[1, 2], ...'ab'].join(''));", "2 5 12ab\n"},
    {"const { a, ...rest } = { a: 1, b: 2, c: 3 }; const [x, , y = 9, ...z] = [1, 2, undefined, 4, 5]; console.log(a, rest, x, y, z);",
     "1 { b: 2, c: 3 } 1 9 [ 4, 5 ]\n"},
    {"console.log(null?.x, undefined?.[f()], (null)?.f(1).g.h); function f() { throw 1; }", "undefined undefined undefined\n"},
    {"let n = 0; const o = { get2: () => (n++, { a: null }) }; o.get2().a ?\?= 4; o.get2().a &&= f(); console.log(n);", "2\n"},
    {"console.log(typeof null, typeof (() => 1), typeof 'x', typeof 1, typeof true, typeof {}, typeof undefined, typeof nowhere);",
     "object function string number boolean object undefined undefined\n"},
    {"console.log(this, (function () { return this; })(), (() => this)());", "undefined undefined undefined\n"},
    {"var a = []; a.b = 1; a[1] = 2; for (const k in a) console.log(k);", "1\nb\n"},
    {"console.error('not here'); console.log();", "\n"},
    // Only undefined is replaced by a default value.
    {"const f = (a = 1, { b = 2, c: [d = 3] = [] } = {}) => [a, b, d].join();"
     "console.log(f(null, { b: null, c: [null] }), f(undefined, { b: undefined, c: [undefined] }), f(0, { b: '', c: [NaN] }));"
     "let x, y; [x = 4, { y = 5 } = 6] = [null, { y: null }]; console.log(x, y);",
     ",, 1,2,3 0,,NaN\nnull null\n"},
}));

// Forty scopes inside of each other, each with one variable that hides the one of
// the same name seven scopes further out. Every third scope is a function.
TEST(Behaviour, OfNamesInManyScopes) {
    constexpr int kLevels = 40;
    constexpr int kNames = 7;
    std::string text = "let far = 0;\n";
    std::string wanted;
    std::string ends;
    for (int level = 0; level < kLevels; ++level) {
        const bool isFunction = level % 3 == 0;
        text += (isFunction ? "(() => { let v" : "{ let v") + std::to_string(level % kNames) + " = " + std::to_string(level) + ";\n";
        text += "far++; console.log(far";
        wanted += std::to_string(level + 1);
        for (int name = 0; name < kNames; ++name) {
            // The closest level around that has this name.
            const int found = level - (level - name + kNames) % kNames;
            text += (found < 0 ? ", typeof v" : ", v") + std::to_string(name);
            wanted += found < 0 ? " undefined" : " " + std::to_string(found);
        }
        text += ");\n";
        wanted += "\n";
        ends.insert(0, isFunction ? "})();\n" : "}\n");
    }
    EXPECT_EQ(outputOf(text + ends), wanted);
}

TEST(Behaviour, OfRandomDependsOnTheSeedOnly) {
    RunOptions options;
    options.hasSeed = true;
    options.seed = 1;
    const char* text = "for (let i = 0; i < 1000; i++) { const r = Math.random(); if (!(r >= 0 && r < 1)) console.log('bad'); }"
                       "console.log(Math.random(), Math.random());";
    const std::string first = runEverywhere(text, options).output;
    options.seed = 2;
    EXPECT_NE(runEverywhere(text, options).output, first);
    EXPECT_EQ(first.find("bad"), std::string::npos);
}

TEST(Behaviour, OfClocks) {
    EXPECT_EQ(outputOf("const a = performance.now(); let i = 0; while (i < 1000) i++; console.log(performance.now() >= a, a >= 0,"
                       "Date.now() > 1.6e12, Number.isInteger(Date.now()));"),
              "true true true true\n");
}

// ----------------------------------------------------------------- messages

std::string messageOf(const std::string& text) {
    const Outcome outcome = runEverywhere(text);
    EXPECT_EQ(outcome.status, 1) << text;
    return outcome.messages;
}

TEST(Messages, NameThePlaceAndTheCalls) {
    EXPECT_EQ(messageOf("function outer() {\n\tconst total = 1;\n\treturn inner(total);\n}\n"
                        "const inner = value => value();\nouter();\n"),
              "test.js:5:24: TypeError: value is not a function\n"
              "    const inner = value => value();\n"
              "                           ^\n"
              "    in inner at test.js:5:24\n"
              "    in outer at test.js:3:9\n"
              "    in <program> at test.js:6:1\n");
    // Tabs are repeated below the line, so the marker stays in its place.
    EXPECT_EQ(messageOf("\tnull.x;"), "test.js:1:7: TypeError: Cannot read properties of null (reading 'x')\n"
                                      "    \tnull.x;\n    \t     ^\n    in <program> at test.js:1:7\n");
}

TEST(Messages, ShowTheRightLineWithAllLineEnds) {
    for (const char* end : {"\n", "\r", "\r\n", "\xE2\x80\xA8", "\xE2\x80\xA9"}) {
        const std::string text = std::string("// one") + end + "/* two" + end + "three */ let s = 'a\\" + end + "b';" + end + end + "  null.x;" + end + "// last";
        EXPECT_EQ(messageOf(text), "test.js:6:8: TypeError: Cannot read properties of null (reading 'x')\n      null.x;\n           ^\n"
                                   "    in <program> at test.js:6:8\n");
    }
}

TEST(Messages, DescribeTheOperand) {
    const auto first = [](const std::string& text) {
        const std::string all = messageOf(text);
        const std::size_t name = all.find(": ") + 2;
        return all.substr(name, all.find('\n') - name);
    };
    EXPECT_EQ(first("const o = { a: {} }; o.a.f(1);"), "TypeError: o.a.f is not a function");
    EXPECT_EQ(first("let o = {}; o.a.b;"), "TypeError: Cannot read properties of undefined (reading 'b')");
    EXPECT_EQ(first("let o; o.a = 1;"), "TypeError: Cannot set properties of undefined (setting 'a')");
    EXPECT_EQ(first("nowhere;"), "ReferenceError: nowhere is not defined");
    EXPECT_EQ(first("nowhere = 1;"), "ReferenceError: nowhere is not defined");
    EXPECT_EQ(first("x; let x;"), "ReferenceError: Cannot access 'x' before initialization");
    EXPECT_EQ(first("const c = 1; c = 2;"), "TypeError: Assignment to constant variable.");
    EXPECT_EQ(first("new (() => 1);"), "TypeError: (intermediate value) is not a constructor");
    EXPECT_EQ(first("const n = 5; for (const x of n);"), "TypeError: n is not iterable");
    EXPECT_EQ(first("1 in 'a';"), "TypeError: Cannot use 'in' operator to search for '1' in a");
    EXPECT_EQ(first("throw 5;"), "uncaught exception: 5");
    EXPECT_EQ(first("throw { a: [1] };"), "uncaught exception: { a: [ 1 ] }");
    EXPECT_EQ(first("throw \"it's \" + 'text';"), "uncaught exception: it's text");
    EXPECT_EQ(first("throw ['text'];"), "uncaught exception: [ 'text' ]");
    EXPECT_EQ(first("const e = new RangeError('text'); e.name = 'Mine'; throw e;"), "Mine: text");
    EXPECT_EQ(first("throw Error();"), "Error");
}

TEST(Messages, GiveThePlaceWhereTheErrorWasMade) {
    EXPECT_EQ(messageOf("const e = new Error('early');\n\nthrow e;").substr(0, 24), "test.js:1:11: Error: ear");
}

TEST(Messages, LeaveOutTheMiddleOfManyCalls) {
    const std::string text = messageOf("function f(n) {\n  if (n === 0) throw new Error('deep');\n  f(n - 1);\n}\nf(100);");
    // The innermost ten calls, a line in the middle, and the outermost ten.
    const std::string before = text.substr(0, text.find("    ... 82 more calls\n"));
    EXPECT_EQ(std::count(before.begin(), before.end(), '\n'), 3 + 10) << text;
    EXPECT_EQ(std::count(text.begin(), text.end(), '\n'), 3 + 20 + 1) << text;
    EXPECT_NE(text.find("in <program> at test.js:5:1\n"), std::string::npos) << text;
}

TEST(Messages, ShortenLongLines) {
    const std::string text = messageOf("var a = '" + repeated("x", 5000) + "'; null.y; var b = '" + repeated("y", 5000) + "';");
    EXPECT_LT(text.size(), 500u) << text;
    EXPECT_NE(text.find("null.y"), std::string::npos) << text;
}

TEST(Messages, SurviveAFailingDescription) {
    // The text of the error comes from the script and can fail as well.
    const Outcome outcome = runEverywhere("throw { toString() { throw 1; }, get: 1 };");
    EXPECT_EQ(outcome.status, 1);
    const Outcome changed = runEverywhere("const e = new Error('a'); e.message = { toString() { throw 1; } }; e.name = null; throw e;");
    EXPECT_EQ(changed.status, 1) << changed;
}

// Name and message of an error can be any value, even the error itself.
TEST(Messages, ShowErrorsInsideOfErrors) {
    EXPECT_EQ(outputOf("const e = new Error('x'); e.name = e; console.log(e);"), "<ref *1> [[Circular *1]: x] { name: [Circular *1] }\n");
    EXPECT_EQ(outputOf("Error.prototype.name = new Error('in'); console.log(new Error('x'));"), "[<ref *1> [[Circular *1]: in]: x]\n");
    const std::string chain = "let e = new Error('x'); for (let i = 0; i < 100000; i++) { const n = new Error(i); n.message = e; e = n; }";
    EXPECT_EQ(outputOf(chain + "console.log(e);"), "[Error: [Error: [Error: [Error]]]]\n");
    EXPECT_NE(messageOf(chain + "throw e;").find(": Error: [Error: [Error: [Error: [Error]]]]\n"), std::string::npos);
    EXPECT_EQ(outputOf("const e = new Error('x'); e.name = ''; console.log(e); e.message = ''; console.log(e); e.message = null; console.log(e);"),
              "[x] { name: '' }\n[] { name: '' }\n[null] { name: '' }\n");
}

TEST(Trace, ReportsStatementsAndInstructions) {
    RunOptions options;
    options.trace = true;
    const std::string text = "let a = 1;\nif (a < 2) a = a + 1;\nconsole.log(a);";
    const Outcome walked = run(text, Route::Interpreter, options);
    EXPECT_EQ(walked.output, "2\n");
    EXPECT_EQ(walked.messages, readWholeFile(std::string(JSTEPS_TEST_DATA) + "/trace_interpreter.txt"));
    const Outcome executed = run(text, Route::Machine, options);
    EXPECT_EQ(executed.output, "2\n");
    EXPECT_EQ(executed.messages, readWholeFile(std::string(JSTEPS_TEST_DATA) + "/trace_machine.txt"));
}

}  // namespace
}  // namespace jsteps::testing
