// Assembly text, binary form, and the check before a program runs.
#include "generator.h"
#include "support.h"

#include "base/fault.h"
#include "bytecode/compiler.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <set>

namespace jsteps::testing {
namespace {

std::string word(std::uint32_t value) {
    std::string out;
    for (int shift = 0; shift < 32; shift += 8) {
        out += static_cast<char>((value >> shift) & 0xFF);
    }
    return out;
}

std::string errorOf(const std::string& assembly) {
    const Outcome outcome = runAssembly(assembly);
    EXPECT_EQ(outcome.status, 3) << assembly << outcome;
    EXPECT_EQ(outcome.output, "");
    return outcome.messages.substr(0, outcome.messages.find('\n'));
}

// ----------------------------------------------------------- assembly text

TEST(Assembly, CanBeWrittenByHand) {
    const Outcome outcome = runAssembly("; prints 5 lines\n"
                                        "function f0 \"main\"\n"
                                        "    set r0, 0\n"
                                        "again:\n"
                                        "    global r2, \"console\" ; where log lives\n"
                                        "    get r1, r2, \"log\"\n"
                                        "    closure r3, f1, c0\n"
                                        "    set r4, undefined\n"
                                        "    set r5, r0\n"
                                        "    call r3, r3, 1\n"
                                        "    call r1, r1, 1\n"
                                        "    inc r0, r0\n"
                                        "    if.lt r0, 5, again\n"
                                        "    return null\n"
                                        "function f1 \"square\" parameters=1\n"
                                        "    mul r0, r0, r0\n"
                                        "    return r0\n");
    EXPECT_EQ(outcome.status, 0) << outcome;
    EXPECT_EQ(outcome.output, "0\n1\n4\n9\n16\n");
}

// The compiler copies the function and `this` into registers first. Written by
// hand they can be asked for when nothing in the script refers to them any more.
TEST(Assembly, KeepsTheRunningFunctionAndItsThis) {
    const std::string text = R"(
function f0
    scope c0, c0, 1
    object r0
    store c0, 0, r0
    closure r1, f1, c0
    put r0, "toString", r1
    unset r1
    text r2, r0                 ; calls f1, which removes itself from the object
    set r0, r2
    global r4, "console"
    get r3, r4, "log"
    set r5, r2
    call r6, r3, 1
    return undefined
function f1 "the function"
    fetch.out r0, 0, 0
    delete r1, r0, "toString"
    store.out 0, 0, undefined
    unset r0
    closure r2, f2, c0          ; makes other objects and lets the collector run
    call r4, r2, 0
    closure r5, f2, c0
    call r7, r5, 0
    self r0
    get r0, r0, "name"
    this r1
    typeof r1, r1
    add r0, r0, r1
    return r0
function f2 "another"
    object r0
    array r1
    append r1, r0
    return r1
)";
    RunOptions options;
    options.collectAlways = true;
    EXPECT_EQ(runAssembly(text, options), (Outcome{0, "the functionobject\n", ""}));
}

// The first fitting guard counts, and its range ends in front of the second label.
TEST(Assembly, GuardsCoverExactlyTheirRange) {
    const auto valueCaughtAt = [](int at) {
        std::string text = "function f0\n    global r2, \"console\"\n    get r1, r2, \"log\"\n    set r3, \"nothing\"\n";
        for (int i = 0; i < 5; ++i) {
            text += "l" + std::to_string(i) + ":\n    " + (i == at ? "throw 1" : "set r0, 0") + "\n";
        }
        return runAssembly(text + "    jump show\n"
                                  "inner:\n    set r3, \"inner\"\n    jump show\n"
                                  "outer:\n    set r3, \"outer\"\n"
                                  "show:\n    call r0, r1, 1\n    return undefined\n"
                                  "    guard l2, l3, inner, c1\n    guard l1, l4, outer, c1\n");
    };
    EXPECT_EQ(valueCaughtAt(0).status, 1);
    EXPECT_EQ(valueCaughtAt(1).output, "outer\n");
    EXPECT_EQ(valueCaughtAt(2).output, "inner\n");
    EXPECT_EQ(valueCaughtAt(3).output, "outer\n");
    EXPECT_EQ(valueCaughtAt(4).status, 1);
    EXPECT_EQ(valueCaughtAt(5).output, "nothing\n");
}

// Guards of files made by hand may overlap in any way, not only as nested ones do.
TEST(Assembly, GuardsCountInTheirOrder) {
    constexpr std::uint32_t kPlaces = 10;
    Random random(7);
    for (int round = 0; round < 60; ++round) {
        struct Range {
            std::uint32_t from, to;
        };
        std::vector<Range> ranges(1 + random.below(6));
        std::string guards, handlers;
        for (std::size_t i = 0; i < ranges.size(); ++i) {
            ranges[i].from = random.below(kPlaces);
            ranges[i].to = ranges[i].from + 1 + random.below(kPlaces - ranges[i].from);
            const std::string number = std::to_string(i);
            guards += "    guard l" + std::to_string(ranges[i].from) + ", l" + std::to_string(ranges[i].to) + ", h" + number + ", c1\n";
            handlers += "h" + number + ":\n    set r3, " + number + "\n    jump show\n";
        }
        const std::uint32_t at = random.below(kPlaces);
        std::string text = "function f0\n    global r2, \"console\"\n    get r1, r2, \"log\"\n";
        for (std::uint32_t i = 0; i <= kPlaces; ++i) {
            text += "l" + std::to_string(i) + ":\n    " + (i == at ? "throw 1" : "set r0, 0") + "\n";
        }
        text += "    return undefined\n" + handlers + "show:\n    call r0, r1, 1\n    return undefined\n" + guards;
        const auto first = std::find_if(ranges.begin(), ranges.end(), [&](const Range& range) { return at >= range.from && at < range.to; });
        const Outcome outcome = runAssembly(text);
        if (first == ranges.end()) {
            EXPECT_EQ(outcome.status, 1) << text;
        } else {
            EXPECT_EQ(outcome.output, std::to_string(first - ranges.begin()) + "\n") << text;
        }
    }
}

TEST(Assembly, KeepsEveryConstant) {
    std::u16string units;
    for (char32_t c = 0; c < 0x10000; c += c < 0x300 ? 1 : 97) {
        units += static_cast<char16_t>(c);
    }
    units += u"\xD83D\xDE00\xDE00\xD83D\"\\\u2028";
    Program program;
    Budget budget;
    ConstantPool pool(program.constants, budget);
    FunctionCode function;
    function.registers = 1;
    const auto add = [&](std::uint32_t constant) {
        Instruction set;
        set.op = Opcode::Set;
        set.operands[1] = constant | kConstantFlag;
        function.code.push_back(set);
    };
    add(pool.text(units));
    add(pool.text(u""));
    for (const Constant::Kind kind :
         {Constant::Kind::Undefined, Constant::Kind::Null, Constant::Kind::False, Constant::Kind::True}) {
        add(pool.special(kind));
    }
    std::uint64_t state = 1;
    for (int i = 0; i < 20000; ++i) {
        state = state * 6364136223846793005u + 1442695040888963407u;
        double value = 0;
        std::memcpy(&value, &state, sizeof value);
        add(pool.number(value != value ? std::numeric_limits<double>::quiet_NaN() : value));
    }
    for (const double value : {0.0, -0.0, 1.0 / 0.0, -1.0 / 0.0, 5e-324, 1.7976931348623157e308, 0.1, 1e21, 123456.0}) {
        add(pool.number(value));
    }
    Instruction end;
    end.op = Opcode::Return;
    end.operands[0] = 0;
    function.code.push_back(end);
    program.functions.push_back(function);
    program.sourceName = "a \"name\" with \\ and \xF0\x9F\x98\x80";

    const std::string binary = programToBinary(program);
    const Program again = assemble(SourceText("x", programToText(program)));
    EXPECT_TRUE(programToBinary(again) == binary);
    EXPECT_TRUE(programToBinary(programFromBinary(binary)) == binary);
    ASSERT_EQ(again.constants.size(), program.constants.size());
    EXPECT_TRUE(again.constants[0].text == units);
}

TEST(Assembly, ReportsFaultsWithTheirPlace) {
    const std::string start = "function f0\n";
    EXPECT_EQ(errorOf(""), "test.jsa:1:1: AssemblyError: the program has no function");
    EXPECT_EQ(errorOf(start), "test.jsa:1:1: AssemblyError: the end of the function can be reached without return, throw or jump");
    EXPECT_EQ(errorOf("  set r0, 1"), "test.jsa:1:3: AssemblyError: this has to be inside of a function");
    EXPECT_EQ(errorOf("function f1"), "test.jsa:1:9: AssemblyError: functions are numbered in order, here is f0");
    EXPECT_EQ(errorOf("function f0 speed=1"), "test.jsa:1:13: AssemblyError: unknown property of a function");
    EXPECT_EQ(errorOf(start + "  fly r0"), "test.jsa:2:3: AssemblyError: unknown instruction 'fly'");
    EXPECT_EQ(errorOf(start + "  set r0"), "test.jsa:2:9: AssemblyError: ',' is missing");
    EXPECT_EQ(errorOf(start + "  set c0, 1"), "test.jsa:2:7: AssemblyError: a register is expected");
    EXPECT_EQ(errorOf(start + "  set r0, x"), "test.jsa:2:11: AssemblyError: a register or a constant is expected");
    EXPECT_EQ(errorOf(start + "  set r0, 0x1F"), "test.jsa:2:11: AssemblyError: a register or a constant is expected");
    EXPECT_EQ(errorOf(start + "  set r0, 1 2"), "test.jsa:2:13: AssemblyError: the line should end here");
    EXPECT_EQ(errorOf(start + "  set r0, \"abc"), "test.jsa:2:15: AssemblyError: the closing quote is missing");
    EXPECT_EQ(errorOf(start + "  set r0, \"\\q\""), "test.jsa:2:12: AssemblyError: unknown escape sequence");
    EXPECT_EQ(errorOf(start + "  set r0, \"\\u12\""), "test.jsa:2:12: AssemblyError: \\u needs four hexadecimal digits");
    EXPECT_EQ(errorOf(start + "  jump there"), "test.jsa:2:8: AssemblyError: there is no label there in this function");
    EXPECT_EQ(errorOf(start + "a:\na:\n"), "test.jsa:3:1: AssemblyError: the label a exists twice");
    EXPECT_EQ(errorOf(start + "  set r0, 1"), "test.jsa:1:1: AssemblyError: the end of the function can be reached without return, throw or jump");
    EXPECT_EQ(errorOf(start + "  jump end\nend:\n"), "test.jsa:2:3: AssemblyError: the jump leaves the function");
    EXPECT_EQ(errorOf(start + "  closure r0, f7, c0\n  return r0"), "test.jsa:2:3: AssemblyError: there is no function f7");
    EXPECT_EQ(errorOf("function f0 registers=1\n  return r1"), "test.jsa:2:3: AssemblyError: there is no register r1");
    EXPECT_EQ(errorOf("function f0 carriers=1\n  scope c1, c0, 1\n  return 1"),
              "test.jsa:2:3: AssemblyError: there is no carrier c1");
    EXPECT_EQ(errorOf("function f0 registers=2\n  call r0, r1, 1\n  return 1"),
              "test.jsa:2:3: AssemblyError: the arguments of the call lie outside of the registers");
    EXPECT_EQ(errorOf("function f0 registers=1 parameters=2\n  return 1"),
              "test.jsa:1:1: AssemblyError: there are more parameters than registers");
    EXPECT_EQ(errorOf(start + "a:\nb:\n  return 1\n  guard a, b, a, c0"),
              "test.jsa:1:1: AssemblyError: a guard has a range that does not exist");
    EXPECT_EQ(errorOf(start + "  set r99999999999, 1"), "test.jsa:2:7: AssemblyError: the number is too large");
    EXPECT_EQ(errorOf(start + "  return 1 @1"), "test.jsa:2:14: AssemblyError: ':' is missing");
    EXPECT_EQ(errorOf("source \"a\"\nsource \"b\""),
              "test.jsa:2:1: AssemblyError: the name of the source stands once, at the start");
}

TEST(Assembly, OfCompiledProgramsHasNotes) {
    const std::string text = "function add(a, b = 2) {\n  return a + b;\n}\nconsole.log(add(1));\n";
    EXPECT_EQ(assemblyOf(text, true), readWholeFile(std::string(JSTEPS_TEST_DATA) + "/assembly.txt"));
    EXPECT_EQ(assemblyOf(text).find(';'), std::string::npos);
}

// The table in docs/bytecode.md has to name every instruction with the operands
// it really takes.
TEST(Assembly, IsDocumentedCompletely) {
    const std::string page = readWholeFile(JSTEPS_SOURCE "/docs/bytecode.md");
    for (std::uint32_t op = 0; op < kOpcodeCount; ++op) {
        const OpcodeInfo& info = infoOf(static_cast<Opcode>(op));
        std::string operands;
        for (const char kind : info.operands) {
            operands += (operands.empty() ? "" : ", ") + std::string(1, kind);
        }
        const std::string row = "| `" + std::string(info.name) + "` | " + (operands.empty() ? "" : "`" + operands + "` ") + "|";
        EXPECT_NE(page.find(row), std::string::npos) << row;
    }
}

// A documented block starts behind a line that names it.
std::string documented(const std::string& file, const std::string& name) {
    const std::string page = readWholeFile(std::string(JSTEPS_SOURCE "/docs/") + file);
    const std::size_t mark = page.find("<!-- " + name + " -->\n```");
    EXPECT_NE(mark, std::string::npos) << name;
    if (mark == std::string::npos) {
        return "";
    }
    const std::size_t start = page.find('\n', page.find("```", mark)) + 1;
    return page.substr(start, page.find("```", start) - start);
}

TEST(Documentation, ShowsWhatTheProgramsReallyPrint) {
    const std::string text = documented("formats.md", "source");
    const auto source = std::make_shared<const SourceText>("demo.js", text);
    Budget budget;
    TextTable texts(budget);
    const TokenList tokens = readTokens(*source, texts, budget);
    EXPECT_EQ(documented("formats.md", "tokens"), printed(printTokens, *source, tokens));
    EXPECT_EQ(documented("formats.md", "tokens --json"), printed(printTokensAsJson, *source, tokens));
    const auto tree = parseProgram(source);
    EXPECT_EQ(documented("formats.md", "ast"), printed(printTree, *tree));
    EXPECT_EQ(documented("formats.md", "ast --json"), printed(printTreeAsJson, *tree));

    const auto other = std::make_shared<const SourceText>("demo.js", documented("bytecode.md", "source"));
    EXPECT_EQ(documented("bytecode.md", "compile"), programToText(compileProgram(*parseProgram(other)), other.get()));

    // The dump of the binary file: offset, bytes, meaning.
    const std::string binary = programToBinary(assemble(SourceText("small.jsa", documented("bytecode.md", "small"))));
    std::string bytes;
    std::istringstream dump(documented("bytecode.md", "bytes"));
    for (std::string line; std::getline(dump, line);) {
        std::istringstream fields(line.substr(0, line.find('|')));
        std::size_t offset = 0;
        fields >> offset;
        EXPECT_EQ(offset, bytes.size()) << line;
        for (std::string field; fields >> field;) {
            bytes += static_cast<char>(std::stoi(field, nullptr, 16));
        }
    }
    EXPECT_TRUE(bytes == binary) << bytes.size() << " and " << binary.size();
}

// ------------------------------------------------------------- binary form

TEST(Binary, IsTheSameEachTime) {
    const std::string text = "const f = (a, b = 'x') => a + b; try { console.log(f(1.5)); } catch (e) { throw e; }";
    EXPECT_TRUE(binaryOf(text) == binaryOf(text));
    EXPECT_TRUE(looksBinary(binaryOf(text)));
    EXPECT_FALSE(looksBinary(assemblyOf(text)));
}

TEST(Binary, ReportsFaultsWithTheirPlace) {
    const std::string good = binaryOf("console.log(1);");
    const auto error = [](const std::string& bytes) {
        const Outcome outcome = runBinary(bytes);
        EXPECT_EQ(outcome.status, 3);
        return outcome.messages;
    };
    EXPECT_EQ(error(""), "test.jsb:0:0: BytecodeError: byte 0: this is not a bytecode file\n");
    EXPECT_EQ(error("JSTEPS\x1A"), "test.jsb:0:0: BytecodeError: byte 7: the file ends too early\n");
    EXPECT_EQ(error("JSTEPS\x1A\x02"), "test.jsb:0:0: BytecodeError: byte 7: version 2 of the format is not supported\n");
    EXPECT_EQ(error(good + "x"), "test.jsb:0:0: BytecodeError: byte " + std::to_string(good.size()) +
                                     ": something follows after the end of the program\n");
    const std::string head = std::string("JSTEPS\x1A\x01") + word(0);
    // Sizes that the file cannot hold are refused before memory is taken.
    EXPECT_EQ(error(head + word(0xFFFFFFFF)),
              "test.jsb:0:0: BytecodeError: byte 12: the file is too short for this number of items\n");
    EXPECT_EQ(error(head + word(1) + "\x09"), "test.jsb:0:0: BytecodeError: byte 16: unknown kind of constant\n");
    EXPECT_EQ(error(head + word(0) + word(0)), "test.jsb:0:0: BytecodeError: function f0: the program has no function\n");
    const std::string function = word(0) + word(0) + word(0) + word(1) + word(1) + std::string(1, '\0');
    EXPECT_EQ(error(head + word(0) + word(1) + function + word(1) + "\xFF"),
              "test.jsb:0:0: BytecodeError: byte 45: unknown instruction 255\n");
    const std::string locked(1, static_cast<char>(Opcode::Locked));
    EXPECT_EQ(error(head + word(0) + word(1) + function + word(1) + locked + word(0) + word(1) + word(0) + word(9) + word(0) + word(0)),
              "test.jsb:0:0: BytecodeError: function f0: a guard has a range that does not exist\n");
}

// Bytecode that passes the check may still make no sense. Then the machine has
// to end with an error of the script.
TEST(Machine, SurvivesNonsense) {
    const auto statusOf = [](const std::string& code) {
        RunOptions options;
        options.maxSteps = 10000;
        options.maxMemory = std::size_t{64} << 20;
        const Outcome outcome = runAssembly("function f0 registers=8 carriers=4\n" + code, options);
        EXPECT_TRUE(outcome.status == 1 || outcome.status == 0 || outcome.status == 4) << code << outcome;
        return outcome;
    };
    // Nothing was put into these registers and carriers.
    EXPECT_NE(statusOf("  return r5").status, 3);
    for (const char* code : {
             "  fetch r0, c2, 0\n  return r0", "  store c3, 5, 1\n  return 1", "  fetch.out r0, 7, 7\n  return r0",
             "  store.out 9, 0, 1\n  return 1", "  scope c1, c3, 2\n  fetch r0, c1, 9\n  return r0",
             "  renew c2\n  return 1", "  next r0, c1, a\na:\n  return r0", "  take r0, c2\n  return r0",
             "  drain r0, c0\n  return r0", "  caught r0, c1\n  return r0", "  rethrow c2", "  append r0, 1\n  return 1",
             "  spread r0, r1\n  return 1", "  gap r3\n  return 1", "  field r0, \"a\", 1\n  return 1",
             "  fields r0, r1\n  return 1", "  others r0, r1, r2\n  return r0", "  name r0, r1\n  return r0",
             "  set r1, 5\n  name r0, r1\n  return 1", "  surplus r0, 4294967295\n  return r0",
             "  arguments r0\n  return r0", "  self r0\n  return r0", "  this r0\n  return r0",
             "  closure r0, f0, c3\n  return r0", "  closure r0, f0, c1\n  call r0, r0, 0\n  return r0",
             "  call r0, r0, 6\n  return r0", "  call.list r0, r0\n  return r0", "  set r2, 3\n  new.list r0, r0\n  return 1",
             "  global r0, \"nowhere\"\n  return r0", "  key r0, r1, r2\n  return r0", "  text r0, r5\n  return r0",
             "  iterate c1, r3\n  return 1", "  iterate.keys c1, r3\n  return 1", "  when r3, 0, a\na:\n  return r3",
             "  unset r0\n  add r0, r0, r0\n  return r0", "  unset r0\n  put r0, \"a\", r0\n  return 1",
             "  array r0\n  unset r1\n  append r0, r1\n  get.at r2, r0, 0\n  typeof r3, r2\n  return r3",
             "  array r0\n  append r0, r0\n  set r3, r0\n  set r4, undefined\n  global r1, \"console\"\n  get r2, r1, \"log\"\n"
             "  set r4, r0\n  call r1, r2, 2\n  return 1",
             "a:\n  jump a", "a:\n  set r0, r0\nb:\n  rethrow c1\nc:\n  jump a\n  guard a, c, a, c1",
             "a:\n  throw 1\nb:\n  return 1\n  guard a, b, a, c0", "  scope c1, c0, 16777216\n  return 1",
             "a:\n  scope c1, c1, 100000\n  closure r1, f0, c1\n  jump a", "  need.object r0\n  return 1",
             "  in r0, r1, r2\n  return r0", "  instanceof r0, r1, r2\n  return r0", "  delete r0, r1, \"a\"\n  return r0",
         }) {
        statusOf(code);
    }
}

TEST(Compiler, ReportsItsLimitsWithAPlace) {
    const auto tree = parseProgram(std::make_shared<const SourceText>("test.js", "let a = 1;\n" + repeated("a = a + 1;\n", 50)));
    EXPECT_NO_THROW(compileProgram(*tree, 60));
    try {
        compileProgram(*tree, 40);
        FAIL();
    } catch (const SyntaxFault& error) {
        EXPECT_GT(error.at().line, 30u);
        EXPECT_NE(std::string(error.what()).find("too"), std::string::npos) << error.what();
    }
    const auto wide = parseProgram(
        std::make_shared<const SourceText>("test.js", "f(" + repeated("1, ", 100) + "1);"));
    EXPECT_THROW(compileProgram(*wide, 50), SyntaxFault);
}

}  // namespace
}  // namespace jsteps::testing
