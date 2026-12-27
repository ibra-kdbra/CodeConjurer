// Nesting, size, memory, steps.
#include "support.h"

#include "base/fault.h"
#include "base/native_stack.h"
#include "bytecode/compiler.h"
#include "run/run.h"

#include <gtest/gtest.h>

#include <ctime>

namespace jsteps::testing {
namespace {

RunOptions withDepth(std::uint32_t depth) {
    RunOptions options;
    options.maxCallDepth = depth;
    return options;
}

TEST(CallDepth, IsTheSameNumberInBothEngines) {
    const std::string text = "let n = 0; function f() { n++; f(); } try { f(); } catch (e) { console.log(n, e.name, e.message); }"
                             "n = 0; try { f(); } catch (e) { console.log(n); }";
    EXPECT_EQ(runEverywhere(text, withDepth(50)).output, "50 RangeError Maximum call stack size exceeded\n50\n");
    if (!JSTEPS_SLOW_BUILD) {
        EXPECT_EQ(runEverywhere(text).output, "10000 RangeError Maximum call stack size exceeded\n10000\n");
    }
    EXPECT_EQ(runEverywhere("(() => 1)();", withDepth(0)).status, 1);
}

// Every way in which a script can call itself, also through the library. In
// builds with sanitizers the native stack can be the tighter bound.
TEST(CallDepth, IsReachedSafelyInAllForms) {
    const std::string nested = repeated("(1 + ", 200) + "f()" + repeated(")", 200);
    for (const std::string& body : std::vector<std::string>{
             "return f() + 1;", "return " + nested + ";", "return [1].map(f);", "[2, 1].sort(f);", "[1].forEach(() => f());",
             "return `${{ toString: f }}`;", "return { valueOf: f } * 1;", "return JSON.stringify({ toJSON: f });",
             "'a'.replace('a', f);", "return f.call(null);", "return f.apply(null, []);", "return f.bind(null)();",
             "return new f();", "return [1].reduce(f, 1);", "Array.from('a', f);", "JSON.parse('1', f);",
             "for (const x of [1]) for (const y in { a: 1 }) { try { f(); } finally { continue; } }",
             "try { return f(); } finally { f.last = 1; }", "const [a = f()] = [];", "return (() => f())();",
             "return { [{ toString: f }]: 1 };", "switch (f()) { case 1: }", "return f(...[1, 2]);",
         }) {
        const std::string text = "function f() { " + body + " }\nlet name = 'none'; try { f(); } catch (e) { name = e.name; } console.log(name);\n"
                                 "function g(n) { return n ? g(n - 1) + 1 : 0; } console.log(g(100));";
        const bool swallows = body.find("continue") != std::string::npos;
        for (const Route route : {Route::Interpreter, Route::Machine}) {
            const Outcome outcome = run(text, route);
            EXPECT_EQ(outcome.output, swallows ? "none\n100\n" : "RangeError\n100\n") << nameOf(route) << ": " << body;
        }
        EXPECT_EQ(runEverywhere(text, withDepth(150)).output, swallows ? "none\n100\n" : "RangeError\n100\n") << body;
    }
}

// A script that is allowed more calls than fit into the native stack gets the
// same error when that is full.
TEST(CallDepth, IsBoundByTheNativeStackAsWell) {
    const auto source = std::make_shared<const SourceText>(
        "test.js", "let n = 0; function f() { n++; return [1].map(f); } try { f(); } catch (e) { console.log(e.name); } console.log(n > 1000);"
                   "let a = []; for (let i = 0; i < 100000; i++) a = [a]; try { JSON.stringify(a); } catch (e) { console.log(e.name); }");
    for (const bool compiled : {false, true}) {
        TextOutput output, messages;
        onLargeStack([&] {
            const std::unique_ptr<SyntaxTree> tree = parseProgram(source);
            const RunOptions options = withDepth(4000000000);
            compiled ? execute(compileProgram(*tree), source.get(), options, output, messages) : interpret(*tree, options, output, messages);
        }, std::size_t{16} << 20);
        EXPECT_EQ(output.text(), "RangeError\ntrue\nRangeError\n") << compiled;
        EXPECT_EQ(messages.text(), "");
    }
}

TEST(CallDepth, HoldsForNestedValues) {
    const std::string start = "let a = []; for (let i = 0; i < 200000; i++) a = [a]; const name = f => { try { return typeof f(); } "
                              "catch (e) { return e.name; } };";
    EXPECT_EQ(runEverywhere(start + "console.log(name(() => String(a)), name(() => JSON.stringify(a)), name(() => a.flat(Infinity)));"
                                    "console.log(a);").output,
              "RangeError RangeError RangeError\n[ [ [ [Array] ] ] ]\n");
    EXPECT_EQ(runEverywhere("let t = '['.repeat(200000); try { JSON.parse(t); } catch (e) { console.log(e.name); }").output,
              "RangeError\n");
}

TEST(CallDepth, HoldsForFunctionsBoundAgainAndAgain) {
    EXPECT_EQ(runEverywhere("let f = function () {}; for (let i = 0; i < 300000; i++) f = f.bind(null);"
                            "for (const g of [() => f(), () => new f()]) try { g(); } catch (e) { console.log(e.name); }"
                            "console.log({} instanceof f);").output,
              "RangeError\nRangeError\nfalse\n");
}

struct Form {
    const char* name;
    std::string before, start, middle, end, after;
};

std::vector<Form> nestedForms() {
    return {
        {"parentheses", "a = ", "(", "1", ")", ";"},
        {"arrays", "a = ", "[", "", "]", ";"},
        {"objects", "a = ", "{ a: ", "1", "}", ";"},
        {"blocks", "", "{", "", "}", ""},
        {"functions", "", "function f() {", "", "}", ""},
        {"arrows", "a = ", "() => ", "1", "", ";"},
        {"operators", "a = ", "- ", "1", "", ";"},
        {"nots", "a = ", "!", "1", "", ";"},
        {"templates", "a = ", "`${", "1", "}`", ";"},
        {"ifs", "", "if (1) ", ";", "", ""},
        {"powers", "a = 1", " ** 1", "", "", ";"},
        {"assignments", "", "a = ", "1", "", ";"},
        {"conditions", "a = ", "1 ? ", "1", " : 2", ";"},
        {"calls", "a = ", "String(", "1", ")", ";"},
        {"indexes", "a = ", "a[", "1", "]", ";"},
        {"loops", "", "for (const x of [1]) ", ";", "", ""},
        {"tries", "", "try {", "", "} finally {}", ""},
        {"patterns", "let ", "[", "b", "]", " = 1;"},
        {"news", "a = ", "new Object(", "1", ")", ";"},
        {"labels", "", "x: {", "", "}", ""},
        {"open", "", "(", "", "", ""},
        {"open templates", "", "`${", "", "", ""},
    };
}

TEST(Nesting, OfAThousandLevelsWorksAndMuchMoreIsReported) {
    for (const Form& form : nestedForms()) {
        const auto made = [&](std::size_t count) {
            return "let a = [0];" + form.before + repeated(form.start, count) + form.middle + repeated(form.end, count) + form.after;
        };
        const std::string name = form.name;
        if (name.compare(0, 4, "open") != 0 && name != "labels") {
            EXPECT_EQ(runEverywhere(made(1000)).status, name == "patterns" ? 1 : 0) << name;
        }
        const Outcome much = run(made(100000), Route::Interpreter);
        EXPECT_EQ(much.status, 3) << name;
        const bool ok = much.messages.find("nested too deeply") != std::string::npos ||
                        much.messages.find("already in use") != std::string::npos;
        EXPECT_TRUE(ok) << name << much.messages.substr(0, 300);
    }
}

TEST(Size, OfFlatProgramsIsNoNesting) {
    const std::size_t scale = JSTEPS_SLOW_BUILD ? 10 : 1;
    EXPECT_EQ(outputOf("console.log(0" + repeated(" + 1", 100000 / scale) + ");"), std::to_string(100000 / scale) + "\n");
    EXPECT_EQ(outputOf("let a = 0;\n" + repeated("a = a + 1;\n", 100000 / scale) + "console.log(a);"), std::to_string(100000 / scale) + "\n");
    EXPECT_EQ(outputOf("const a = [" + repeated("1,", 100000 / scale) + "]; console.log(a.length);"), std::to_string(100000 / scale) + "\n");
    std::string branches = "const n = 19999;\n";
    for (int i = 0; i < 20000; ++i) {
        branches += "if (n === " + std::to_string(i) + ") console.log(n); else ";
    }
    EXPECT_EQ(outputOf(branches + ";"), "19999\n");
    EXPECT_EQ(outputOf("console.log(''" + repeated(" || ''", 50000 / scale) + ", 1" + repeated(" && 1", 50000 / scale) + ");"), " 1\n");
    EXPECT_EQ(outputOf("const o = { f() { return this; }, n: 7 }; console.log(o" + repeated(".f()", 50000 / scale) + ".n);"), "7\n");
    EXPECT_EQ(outputOf("function f() { return arguments.length; } console.log(f(1" + repeated(", 1", 50000 / scale) + "));"),
              std::to_string(50000 / scale + 1) + "\n");
    std::string many;
    for (std::size_t i = 0; i < 20000 / scale; ++i) {
        many += "let v" + std::to_string(i) + " = 'text" + std::to_string(i) + "'; function f" + std::to_string(i) + "() { return v" +
                std::to_string(i) + "; }\n";
    }
    EXPECT_EQ(outputOf(many + "console.log(f1999());"), "text1999\n");
    // Longer than any block that is read at once.
    EXPECT_EQ(outputOf("/*" + repeated("x", 1 << 20) + "*/ console.log('" + repeated("y", 1 << 20) + "'.length);"), "1048576\n");
}

// Processor time that a successful program needs, in seconds.
double timeOf(const std::string& text, const std::string& output) {
    const std::clock_t start = std::clock();
    EXPECT_EQ(run(text, Route::Machine), (Outcome{0, output, ""}));
    return static_cast<double>(std::clock() - start) / CLOCKS_PER_SEC;
}

// If each exception looked through all try statements of the function, the second
// program would need more than a hundred times as long as the first one.
TEST(Size, OfAFunctionDoesNotSlowExceptions) {
    const std::size_t scale = JSTEPS_SLOW_BUILD ? 10 : 1;
    const std::string throws = std::to_string(500000 / scale);
    const std::string loop = "for (let i = 0; i < " + throws + "; i++) { try { throw 1; } catch (e) { n += e; } } console.log(n);";
    const double usual = timeOf("let n = 0;" + loop, throws + "\n");
    const double large = timeOf("let n = 0, m = 0;" + repeated("try { m++; } catch { }\n", 100000 / scale) + loop, throws + "\n");
    EXPECT_LT(large, 10 * usual + 3);
}

// The same for names whose use or declaration would look through all scopes around it.
TEST(Size, OfNestedScopesDoesNotSlowNames) {
    const std::size_t count = JSTEPS_SLOW_BUILD ? 100000 : 1000000;
    const std::string levels = repeated("{ let own;", 2000), ends = repeated("}", 2000);
    const std::string uses = repeated("n++;", count), declarations = repeated("var n;", count);
    const std::string total = std::to_string(count) + "\n";
    const double usual = timeOf("let n = 0;" + uses + "console.log(n);", total);
    EXPECT_LT(timeOf("let n = 0;" + levels + uses + ends + "console.log(n);", total), 10 * usual + 3);
    EXPECT_LT(timeOf(levels + declarations + ends + "console.log(n);", "undefined\n"), 10 * usual + 3);
}

TEST(Steps, AreLimited) {
    RunOptions options;
    options.maxSteps = 100000;
    for (const char* text : {"while (true);", "for (;;) { try { throw 1; } catch { } finally { continue; } }", "function f() { f(); } for (;;) try { f(); } catch { }",
                             "do { [1, 2, 3].map(x => x); } while (1)"}) {
        const Outcome outcome = runEverywhere(text, options);
        EXPECT_EQ(outcome.status, 4) << text;
        EXPECT_NE(outcome.messages.find("100000 steps"), std::string::npos) << outcome;
    }
    EXPECT_EQ(runEverywhere("console.log(1);", options).status, 0);
    // What was written before stays.
    EXPECT_EQ(runEverywhere("console.log('before'); while (true);", options).output, "before\n");
}

TEST(Memory, IsLimited) {
    RunOptions options;
    options.maxMemory = std::size_t{16} << 20;
    for (const char* text : {
             "const a = []; for (;;) a.push({ a: 1 });", "let s = 'x'; const a = []; for (;;) { s += 'y'; a.push(s + a.length); a[a.length - 1][0]; }",
             "const a = []; for (;;) a.push(() => a);", "new Array(4000000000).fill(0);", "let a = [1]; for (;;) a = a.concat(a);",
             "const o = {}; for (let i = 0; ; i++) o['k' + i] = i;", "let s = 'ab'; for (;;) s = s.split('').concat(s).join('');",
             "'x'.repeat(100000000);", "JSON.stringify([[['x'.repeat(5000000)], 'x'.repeat(5000000)], 'x'.repeat(5000000)]);",
             // What an object holds outside of its cell: at most 20 rounds with 1 MB each.
             "const a = [], f = () => 1, list = Array(125000).fill(0); for (let i = 0; i < 20; i++) a.push(f.bind(null, ...list));",
             // 60,000 errors with 20 calls each; without their calls they need about 7 MB.
             "const a = [], f = n => n ? f(n - 1) : a.push(new Error('x')); for (let i = 0; i < 60000; i++) f(25);",
         }) {
        for (const Route route : {Route::Interpreter, Route::Machine}) {
            const Outcome outcome = run(text, route, options);
            EXPECT_EQ(outcome.status, 4) << nameOf(route) << ": " << text << outcome;
        }
    }
    options.maxMemory = 1000;  // not even enough for the library
    EXPECT_EQ(runEverywhere("1;", options).status, 4);
}

// Also the text that a function of the library is still putting together. The
// results would need hundreds of megabytes.
TEST(Memory, OfUnfinishedTextsCounts) {
    RunOptions options;
    options.maxMemory = std::size_t{16} << 20;
    const std::string start = "const s = 'x'.repeat(3e6), a = [], o = {}; for (let i = 0; i < 80; i++) { a.push(s); o['k' + i] = s; }"
                              "const short = 'y'.repeat(9999), b = {}; for (let i = 0; i < 9999; i++) b['k' + i] = short; console.log('ready');";
    for (const char* text : {"a.join();", "JSON.stringify(o);", "JSON.stringify(s, (k, v) => k === '' ? a : v);", "s.replaceAll('x', '1234567890');",
                             "s.replaceAll('x', () => '1234567890');", "s.replace('', a);", "s.toUpperCase().toLowerCase() + a.join('');", "console.log(b);",
                             "String(a);", "Object.keys(new String('x'.repeat(5e6)));"}) {
        const Outcome outcome = runEverywhere(start + text, options);
        EXPECT_EQ(outcome, (Outcome{4, "ready\n", "the script needs more than 16 MiB of memory\n"})) << text;
    }
    // A long result takes the place of the text that it was made from.
    EXPECT_EQ(runEverywhere(start + "for (let i = 0; i < 40; i++) { const t = [s, s].join(''); if (t.length !== 6e6 || t[5999999] !== 'x') throw i; }", options).status, 4);
    options.maxMemory = std::size_t{40} << 20;
    EXPECT_EQ(runEverywhere(start + "for (let i = 0; i < 40; i++) { const t = [s, s].join(''); if (t.length !== 6e6 || t[5999999] !== 'x') throw i; }", options),
              (Outcome{0, "ready\n", ""}));
}

// The parts of a line are written one after the other, and in pieces if they are
// long. They must fit together again, also in the middle of a surrogate pair.
TEST(Memory, IsNotNeededForLongLines) {
    class Pieces : public Output {
    public:
        void write(std::string_view text) override {
            largest = std::max(largest, text.size());
            total += text.size();
        }
        std::size_t largest = 0, total = 0;
    };
    const auto source = std::make_shared<const SourceText>(
        "test.js", "const s = 'x'.repeat(2e7); console.log(s, s); console.error(s, [1]); throw new Error(s);");
    for (const bool compiled : {false, true}) {
        Pieces output, messages;
        const std::unique_ptr<SyntaxTree> tree = parseProgram(source);
        compiled ? execute(compileProgram(*tree), source.get(), {}, output, messages) : interpret(*tree, {}, output, messages);
        EXPECT_EQ(output.total, 40000002u);
        EXPECT_GT(messages.total, 40000000u);
        EXPECT_LT(std::max(output.largest, messages.largest), std::size_t{2} << 20);
    }

    std::string wanted = "a [ 1 ] ";
    for (const char* start : {"", "a"}) {
        wanted += start + repeated("\xF0\x9F\x98\x80", 1000000) + " ";
    }
    EXPECT_TRUE(outputOf("const s = '\xF0\x9F\x98\x80'.repeat(1000000); console.log('a', [1], s, 'a' + s, null);") == wanted + "null\n");
}

// Values in a report or a trace can be of any size. What cannot be a string of
// the script must not end the program itself.
TEST(Memory, IsNotNeededToReportLargeValues) {
    const std::string start = "const s = 'x'.repeat(10000), list = Array(100).fill(Array(100).fill(Array(100).fill(s)));";
    RunOptions options;
    options.maxMemory = std::size_t{8} << 20;
    const Outcome thrown = runEverywhere(start + "throw list;", options);
    EXPECT_EQ(thrown.status, 1);
    EXPECT_LT(thrown.messages.size(), 30000u);
    EXPECT_NE(thrown.messages.find("', ... ]"), std::string::npos) << thrown;
    EXPECT_EQ(runEverywhere(start + "const e = new Error(); e.message = list; throw e;", options).status, 1);
    options.trace = true;
    for (const Route route : {Route::Interpreter, Route::Machine}) {
        const Outcome traced = run(start + "console.log(list.length);", route, options);
        EXPECT_EQ(traced.status, 0) << nameOf(route);
        EXPECT_EQ(traced.output, "100\n");
        EXPECT_LT(traced.messages.size(), 200000u);
    }
}

// Tokens, tree and instructions take much more memory than the text itself.
TEST(Memory, OfReadingAProgramIsLimited) {
    const auto message = [](const auto& read) -> std::string {
        try {
            read();
        } catch (const LimitReached& limit) {
            return limit.what();
        }
        return "";
    };
    const std::string tooLarge = "the program is too large, reading it needs more than 4 MiB of memory";
    constexpr std::size_t kSmall = std::size_t{4} << 20, kLarge = std::size_t{64} << 20;
    std::string names, texts;
    for (int i = 0; i < 20000; ++i) {
        names += "let v" + std::to_string(i) + ";\n";
        texts += "'" + std::to_string(i) + "';\n";
    }
    for (const std::string& text : {repeated("a=1;", 20000), repeated("()=>1;\n", 20000), "a = [0" + repeated(",0", 50000) + "]", names, texts}) {
        const auto source = std::make_shared<const SourceText>("test.js", text);
        EXPECT_EQ(message([&] { parseProgram(source, kSmall); }), tooLarge) << text.substr(0, 40);
        std::unique_ptr<SyntaxTree> tree;
        EXPECT_EQ(message([&] { tree = parseProgram(source, kLarge); }), "");
        const std::size_t before = tree->budget.used();
        const Program program = compileProgram(*tree);
        EXPECT_GT(tree->budget.used(), before + program.functions[0].code.size() * sizeof(Instruction));

        const std::string binary = programToBinary(program);
        EXPECT_EQ(message([&] { programFromBinary(binary, binary.size() / 2); }).substr(0, 28), "the program is too large, re");
        EXPECT_EQ(message([&] { programFromBinary(binary, kLarge); }), "");
        const SourceText assembly("test.jsa", programToText(program));
        EXPECT_EQ(message([&] { assemble(assembly, binary.size() / 2); }).substr(0, 28), "the program is too large, re");
        EXPECT_EQ(message([&] { assemble(assembly, kLarge); }), "");
    }
    // The tokens are released before the tree is used.
    const auto list = std::make_shared<const SourceText>("test.js", repeated(";", 100000));
    EXPECT_LT(parseProgram(list, kLarge)->budget.used(), 100000 * sizeof(Token));
}

// The list that a reviver puts in can be longer than anything that fits into memory.
TEST(Memory, IsNotNeededForGapsInJson) {
    EXPECT_EQ(outputOf("let n = 0; try { JSON.parse('[1, 2]', function (key, value) { if (++n === 1) this[1] = new Array(4294967295);"
                       "if (n === 100) throw key; return value; }); } catch (e) { console.log(e); }"),
              "98\n");
}

TEST(Memory, IsReleasedWhileTheScriptRuns) {
    RunOptions options;
    options.maxMemory = std::size_t{32} << 20;
    // Also what an object holds outside of its cell: 80 MB of arguments, and two times 1.1 MB of active calls.
    EXPECT_EQ(runEverywhere("const f = (...a) => a.length, list = Array(100000).fill(0); let last = 0;"
                            "for (let i = 0; i < 100; i++) last += f.bind(null, ...list)(1); console.log(last);", options).output,
              "10000100\n");
    RunOptions small;
    small.maxMemory = std::size_t{1} << 20;
    EXPECT_EQ(runEverywhere("const f = (n, what) => { if (n) f(n - 1, what); else throw what || new Error('x'); }; let last = 0;"
                            "for (let i = 0; i < 7000; i++) { try { f(20, i % 2); } catch (e) { last += e === 1 ? 1 : 2; } } console.log(last);", small).output,
              "10500\n");
    const std::string rounds = JSTEPS_SLOW_BUILD ? "200000" : "2000000";
    EXPECT_EQ(runEverywhere("let last; for (let i = 0; i < " + rounds + "; i++) { const a = { i }, b = { a }; a.b = b; last = a; } console.log(last.b.a.i);", options).output,
              std::to_string(std::stoi(rounds) - 1) + "\n");
    EXPECT_EQ(runEverywhere("let s; for (let i = 0; i < 100000; i++) { s = 'n' + i; const f = () => s; s = f() + [i]; } console.log(s);", options).output,
              "n9999999999\n");
}

// The script can throw away the constructors, but not the prototypes behind
// literals and errors.
TEST(Memory, KeepsWhatTheLanguageItselfNeeds) {
    RunOptions options;
    options.collectAlways = true;
    EXPECT_EQ(runEverywhere("Object = Array = String = Number = Boolean = RangeError = TypeError = ReferenceError = Error = null;"
                            "const churn = () => { let last; for (let i = 0; i < 30; i++) last = { i, text: 'n' + i, f: () => [i] }; return last; };"
                            "churn(); churn();"
                            "console.log({ a: 1 }.hasOwnProperty('a'), [3, 1].concat(2).join(), 'text'.slice(1), (2.5).toFixed(2), true.toString(), churn.bind(null)().i);"
                            "for (const f of [() => null.x, () => nothing, () => [].length = -1]) { churn(); try { f(); } catch (e) { console.log(e.name, e.message); } }",
                            options).output,
              "true 3,1,2 ext 2.50 true 29\nTypeError Cannot read properties of null (reading 'x')\n"
              "ReferenceError nothing is not defined\nRangeError Invalid array length\n");
}

// Here no function is left that leads to the prototype of all functions.
TEST(Memory, KeepsThePrototypeOfFunctionsWithoutFunctions) {
    RunOptions options;
    options.collectAlways = true;
    const Outcome outcome = runEverywhere(
        "(() => { const names = ('constructor hasOwnProperty isPrototypeOf toString valueOf toFixed at concat every fill filter find findIndex findLast '"
        "    + 'findLastIndex flat flatMap forEach includes indexOf join lastIndexOf map pop push reduce reduceRight reverse shift slice some sort '"
        "    + 'splice unshift charAt charCodeAt codePointAt endsWith padEnd padStart repeat replace replaceAll split startsWith substring '"
        "    + 'toLowerCase toUpperCase trim trimEnd trimStart').split(' ');"
        "  for (const type of [Object, Array, String, Number, Boolean, Error, TypeError, RangeError, ReferenceError, SyntaxError])"
        "    for (const name of names) delete type.prototype[name]; })();\n"
        "Object = Array = String = Number = Boolean = Error = TypeError = RangeError = ReferenceError = SyntaxError = null;"
        "Math = JSON = performance = console = parseInt = parseFloat = isNaN = isFinite = Date.now = null;"
        "let last; for (let i = 0; i < 300; i++) last = { i, list: [i, 'n' + i] };"
        "const add = (a, b) => a + b;\n"
        "throw add.bind(null, 'the sum is ').call(null, last.i) + typeof add.apply;",
        options);
    EXPECT_EQ(outcome.status, 1);
    EXPECT_NE(outcome.messages.find("uncaught exception: the sum is 299function\n"), std::string::npos) << outcome.messages;
}

TEST(Memory, FollowsTheNumberOfElements) {
    RunOptions options;
    options.maxMemory = std::size_t{16} << 20;
    EXPECT_EQ(runEverywhere("const a = []; a[4000000000] = 1; a[5] = 2; console.log(a.length, a.indexOf(1), a.slice(-1), Object.keys(a).join());"
                            "let n = 0; a.forEach(() => n++); a.length = 10; console.log(n, a.length, a.pop(), a[5]);", options).output,
              "4000000001 4000000000 [ 1 ] 5,4000000000\n2 10 undefined 2\n");
    // Gaps cost no time either.
    EXPECT_EQ(runEverywhere("const a = [1, 2]; a[4000000000] = 3; console.log(a.join(''), a.reverse().lastIndexOf(1), a.sort().indexOf(3), a.shift(), a.length);"
                            "try { a.join(); } catch (e) { console.log(e.message); }"
                            "Array.prototype[1] = 'p'; console.log([1, , 3].join(), Array(3).join('-')); delete Array.prototype[1];", options).output,
              "123 4000000000 2 1 4000000000\nInvalid string length\n1,p,3 -p-\n");
}

TEST(Memory, FollowsTheNumberOfElementsWhileAnArrayGrows) {
    RunOptions options;
    options.maxMemory = std::size_t{32} << 20;
    EXPECT_EQ(runEverywhere("const a = []; for (let i = 1024; i < 4e9; i *= 4) a[i] = 1; console.log(a.length);"
                            "const b = []; for (let i = 0; i < 200000; i++) b[i * 1000] = i; console.log(b.length, b[199999000]);"
                            "const c = [1]; for (let i = 0; i < 28; i++) c[c.length * 2] = i; console.log(c.length);", options).output,
              "1073741825\n199999001 199999\n536870911\n");
    // Filled from the end or in any order it is one block sooner or later.
    EXPECT_EQ(runEverywhere("const a = [], b = []; for (let i = 2e5; i-- > 0;) a[i] = i; for (let i = 0; i < 2e5; i++) b[i * 7919 % 2e5] = i;"
                            "let n = 0; for (let i = 0; i < 2e5; i++) n += a[i] + b[i]; console.log(n);", options).output,
              "39999800000\n");
}

// Each time 32 MB in all, of which nearly nothing is left.
TEST(Memory, OfAShortenedArrayIsGivenBack) {
    RunOptions options;
    options.maxMemory = std::size_t{16} << 20;
    for (const char* shorten : {"a.length = 3;", "a.splice(1, 99997);", "a.splice(3);", "a.length = 2000; while (a.length > 3) a.pop();",
                                "a.length = 6000; while (a.length > 3) a.shift();", "for (let k = 99999; k > 2; k--) delete a[k]; a.length = 3;"}) {
        EXPECT_EQ(runEverywhere(std::string("const all = []; for (let i = 0; i < 40; i++) { const a = Array(100000).fill(i);") + shorten +
                                    " a.push('end'); all.push(a); } console.log(all.length, all[39], all[7].length);", options).output,
                  "40 [ 39, 39, 39, 'end' ] 4\n") << shorten;
    }
}

TEST(Strings, HaveALongestLength) {
    EXPECT_EQ(outputOf("let s = 'x'; try { for (;;) s += s; } catch (e) { console.log(e.name, e.message, s.length); }"
                       "for (const f of [() => 'ab'.repeat(2 ** 28), () => 'a'.padStart(2 ** 29), () => `${s}${s}`]) "
                       "try { f(); console.log('no error'); } catch (e) { console.log(e.name); }"),
              "RangeError Invalid string length 268435456\nRangeError\nRangeError\nRangeError\n");
}

// Would take minutes if the search began again after every difference.
TEST(Strings, AreSearchedInOneGo) {
    const std::string start = JSTEPS_SLOW_BUILD ? "const n = 1e5;" : "const n = 2e6;";
    EXPECT_EQ(outputOf(start + "const a = 'a'.repeat(n), half = 'a'.repeat(n / 2), text = a + 'b' + half;"
                       "console.log(a.indexOf(half + 'b'), a.includes('b' + half), a.lastIndexOf('b' + half), a.split(half + 'b').length, a.replaceAll(half + 'b', '').length === n);"
                       "console.log(text.indexOf(half + 'b') === n / 2, text.lastIndexOf('b' + half) === n, text.split(half + 'b').map(s => s.length === n / 2).join(), text.replace('b' + half, 'c').length === n + 1);"),
              "-1 false -1 1 true\ntrue true true,true true\n");
}

// Would take minutes if each step copied the text.
TEST(Strings, GrowInSmallSteps) {
    const std::string count = JSTEPS_SLOW_BUILD ? "100000" : "1000000";
    EXPECT_EQ(outputOf("let s = '', t = ''; for (let i = 0; i < " + count + "; i++) { s += 'ab'; t = 'c' + t; } console.log(s.length, t.length, s[5]);"),
              std::to_string(std::stoi(count) * 2) + " " + count + " b\n");
}

}  // namespace
}  // namespace jsteps::testing
