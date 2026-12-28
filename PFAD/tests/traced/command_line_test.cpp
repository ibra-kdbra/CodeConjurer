// Options, messages and the exit status.
#include "support/traced.h"

#include <csignal>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

using namespace testing_support;

namespace {

const char* const source = R"(#include <cstdio>
#include <cstdlib>
struct Box { int size; Box* next; };
namespace shop { int price(int n) { return n * 2; } void label(const char* text) {} }
int sum(const int* values, int count) { int s = 0; for (int i = 0; i < count; ++i) s += values[i]; return s; }
void nested(Box* box) {}
int down(int n) { return n == 0 ? 0 : down(n - 1); }
int main(int argc, char** argv) {
    const int values[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    Box c{3, nullptr}, b{2, &c}, a{1, &b};
    shop::price(4);
    shop::price(5);
    shop::label("0123456789");
    sum(values, 12);
    nested(&a);
    down(3);
    return argc > 1 ? std::atoi(argv[1]) : 0;
}
)";

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

class CommandLine : public ::testing::Test {
protected:
    void SetUp() override {
        workspace.write("test.cpp", source);
        ASSERT_TRUE(compile(workspace, "test.cpp", "program"));
    }
    RunResult tool(const std::vector<std::string>& arguments, const RunSettings& settings = {}) {
        const RunResult result = calltrace(workspace, arguments, settings);
        expectClean(result);
        return result;
    }
    void expectFailure(const std::vector<std::string>& arguments, int status, const std::string& message) {
        const RunResult result = tool(arguments);
        EXPECT_EQ(result.status, status) << result.err;
        EXPECT_EQ(result.err, message);
        EXPECT_EQ(result.out, "");
    }

    Workspace workspace;
};

#define NEEDS_TRACING REQUIRE_TRACING()

TEST_F(CommandLine, HelpAndVersion) {
    const RunResult help = tool({"--help"});
    EXPECT_EQ(help.status, 0);
    EXPECT_EQ(help.err, "");
    for (const char* option :
         {"-o, --output FILE", "--json", "-f, --function PATTERN", "-x, --exclude PATTERN", "--file PATTERN",
          "--exclude-file PATTERN", "-l, --list", "-r, --return", "-c, --count", "--time", "-d, --depth N",
          "--max-calls N", "--elements N", "--string N", "--nesting N", "--pointer-elements NAME=N", "-p, --pid PID",
          "--no-follow", "--libraries", "--aslr", "--addresses", "--no-types", "--color WHEN", "-h, --help", "--version"})
        EXPECT_TRUE(contains(help.out, option)) << option;
    for (const std::string& line : lines(help.out)) EXPECT_LE(line.size(), 105u) << line;
    EXPECT_EQ(tool({"-h"}).out, help.out);
    EXPECT_EQ(tool({"--version"}).out, "calltrace " CALLTRACE_VERSION "\n");
}

TEST_F(CommandLine, WrongUse) {
    const std::string hint = "calltrace: the options are listed by 'calltrace --help'\n";
    const struct {
        std::vector<std::string> arguments;
        std::string message;
    } cases[] = {
        {{}, "the name of the program is missing"},
        {{"-r"}, "the name of the program is missing"},
        {{""}, "the name of the program is empty"},
        {{"--unknown", "./program"}, "unknown option '--unknown'"},
        {{"-q", "./program"}, "unknown option '-q'"},
        {{"-rq", "./program"}, "unknown option '-q'"},
        {{"--json=yes", "./program"}, "--json takes no argument"},
        {{"-o"}, "-o needs an argument"},
        {{"--depth"}, "--depth needs an argument"},
        {{"--depth", "x", "./program"}, "--depth: 'x' is not a whole number"},
        {{"--depth", "", "./program"}, "--depth: '' is not a whole number"},
        {{"--depth", "3x", "./program"}, "--depth: '3x' is not a whole number"},
        {{"--depth", "-1", "./program"}, "--depth: -1 is not between 0 and 2147483647"},
        {{"--depth", "99999999999", "./program"}, "--depth: 99999999999 is not between 0 and 2147483647"},
        {{"--elements=1000001", "./program"}, "--elements: 1000001 is not between 0 and 1000000"},
        {{"--max-calls", "0", "./program"}, "--max-calls: 0 is not between 1 and 18446744073709551615"},
        {{"--pid", "0"}, "--pid: 0 is not between 1 and 2147483647"},
        {{"--pointer-elements", "data", "./program"}, "--pointer-elements: 'data' does not have the form NAME=N"},
        {{"--pointer-elements", "=3", "./program"}, "--pointer-elements: '=3' does not have the form NAME=N"},
        {{"--pointer-elements", "data=-1", "./program"},
         "--pointer-elements: '-1' is neither a number nor the name of a parameter"},
        {{"--color", "blue", "./program"}, "--color: 'blue' is not one of auto, always, never"},
        {{"-r", "-c", "./program"}, "--count and --return exclude each other"},
        {{"--time", "./program"}, "--time only works together with --count"},
        {{"--pid", "5", "./program"}, "--pid and a program exclude each other"},
        {{"--list", "--pid", "5"}, "--list needs a program, not --pid"},
    };
    for (const auto& item : cases) expectFailure(item.arguments, 125, "calltrace: " + item.message + "\n" + hint);
}

TEST_F(CommandLine, ProgramsThatCannotBeStarted) {
    workspace.write("script", "#!/bin/sh\necho hello\n");
    workspace.write("text", "just text");
    workspace.write("empty", "");
    workspace.write("locked", workspace.read("program"));
    for (const char* name : {"script", "text", "empty"}) chmod(workspace.path(name).c_str(), 0755);
    std::filesystem::create_directory(workspace.path("directory"));
    ASSERT_TRUE(compile(workspace, "test.cpp", "plain", {"-O0"}));
    ASSERT_EQ(run({"strip", workspace.path("program"), "-o", workspace.path("stripped")}).status, 0);

    expectFailure({"./missing"}, 127, "calltrace: ./missing: No such file or directory\n");
    expectFailure({"./program/x"}, 127, "calltrace: ./program/x: Not a directory\n");
    expectFailure({"calltrace-test-missing"}, 127, "calltrace: calltrace-test-missing: not found in PATH\n");
    expectFailure({"program"}, 127,
                  "calltrace: program: not found in PATH; to start the program in the current directory, write ./program\n");
    expectFailure({"./directory"}, 126, "calltrace: ./directory: Is a directory\n");
    expectFailure({"./locked"}, 126, "calltrace: ./locked: Permission denied\n");
    expectFailure({"./script"}, 125,
                  "calltrace: ./script: this is a script, not a compiled program; trace its interpreter instead\n");
    expectFailure({"./text"}, 125, "calltrace: ./text: not an ELF program\n");
    expectFailure({"./empty"}, 125, "calltrace: ./empty: the file is empty\n");
    expectFailure({"./plain"}, 125, "calltrace: ./plain: no debug information; compile it with -g\n");
    expectFailure({"./stripped"}, 125, "calltrace: ./stripped: no debug information; compile it with -g\n");
    expectFailure({"--list", "./plain"}, 125, "calltrace: ./plain: no debug information; compile it with -g\n");

    std::string changed = workspace.read("program");
    changed[4] = 1;  // class
    workspace.write("narrow", changed);
    chmod(workspace.path("narrow").c_str(), 0755);
    expectFailure({"./narrow"}, 125, "calltrace: ./narrow: 32-bit programs are not supported\n");
    changed = workspace.read("program");
    changed[18] = static_cast<char>(183);  // processor: 64-bit ARM
    workspace.write("foreign", changed);
    chmod(workspace.path("foreign").c_str(), 0755);
    const RunResult foreign = tool({"./foreign"});
    EXPECT_EQ(foreign.status, 125);
    EXPECT_TRUE(contains(foreign.err, "calltrace: ./foreign: ")) << foreign.err;
    EXPECT_TRUE(contains(foreign.err, "processor")) << foreign.err;
}

TEST_F(CommandLine, SearchInPath) {
    NEEDS_TRACING;
    workspace.write("bin/tool-for-test", workspace.read("program"));
    chmod(workspace.path("bin/tool-for-test").c_str(), 0755);
    RunSettings settings;
    settings.environment = {{"PATH", "/nonexistent:" + workspace.path("bin") + ":/usr/bin:/bin"}};
    const RunResult result = tool({"-f", "main", "tool-for-test", "6"}, settings);
    EXPECT_EQ(result.status, 6);
    EXPECT_EQ(result.err, "main(int argc = 2, char** argv = [\"tool-for-test\", \"6\"])   test.cpp:8\n");
}

TEST_F(CommandLine, OptionsEndAtTheProgram) {
    NEEDS_TRACING;
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{"-f", "main", "./program", "7", "-r", "--help"},
          std::vector<std::string>{"-fmain", "--", "./program", "7", "-r", "--help"},
          std::vector<std::string>{"--function=main", "./program", "7", "-r", "--help"}}) {
        const RunResult result = tool(arguments);
        EXPECT_EQ(result.status, 7);
        EXPECT_EQ(result.err,
                  "main(int argc = 4, char** argv = [\"./program\", \"7\", \"-r\", \"--help\"])   test.cpp:8\n");
    }
}

TEST_F(CommandLine, List) {
    const RunResult all = tool({"--list", "./program"});
    EXPECT_EQ(all.status, 0);
    EXPECT_EQ(all.err, "");
    EXPECT_EQ(all.out, "shop::label   test.cpp:4\nshop::price   test.cpp:4\nsum   test.cpp:5\nnested   test.cpp:6\n"
                       "down   test.cpp:7\nmain   test.cpp:8\n");
    EXPECT_EQ(tool({"-l", "-f", "shop::*", "-x", "*::label", "./program"}).out, "shop::price   test.cpp:4\n");
    EXPECT_EQ(tool({"-l", "--json", "-f", "s?m", "./program"}).out,
              "{\"event\":\"function\",\"function\":\"sum\",\"file\":\"test.cpp\",\"line\":5}\n");
    EXPECT_EQ(tool({"-l", "-f", "sum", "-o", "listed", "./program"}).out, "");
    EXPECT_EQ(workspace.read("listed"), "sum   test.cpp:5\n");
    RunSettings full;
    full.outputFile = "/dev/full";
    const RunResult failed = tool({"-l", "./program"}, full);
    EXPECT_EQ(failed.status, 125);
    EXPECT_EQ(failed.err, "calltrace: the list could not be written: No space left on device\n");
}

TEST_F(CommandLine, SelectionOfFunctionsAndFiles) {
    NEEDS_TRACING;
    workspace.write("lib/helper.h", "inline int helper(int n) { return n; }\nstruct Tool { void use() {} };\n");
    workspace.write("two.cpp", "#include \"lib/helper.h\"\nint own(int n) { return n; }\n"
                               "int main() { helper(1); own(2); Tool().use(); }\n");
    ASSERT_TRUE(compile(workspace, "two.cpp", "two"));
    const std::string helper = "helper(int n = 1)   lib/helper.h:1\n";
    const std::string own = "own(int n = 2)   two.cpp:2\n";
    const std::string use = "Tool::use(Tool* this = ADDR -> {})   lib/helper.h:2\n";
    const std::string mainLine = "main()   two.cpp:3\n";
    const auto report = [&](std::vector<std::string> options) {
        options.push_back("./two");
        return withoutAddresses(tool(options).err);
    };
    EXPECT_EQ(report({}), mainLine + "  " + helper + "  " + own + "  " + use);
    EXPECT_EQ(report({"-f", "own"}), own);
    EXPECT_EQ(report({"-f", "own", "-f", "h*r"}), helper + own);
    EXPECT_EQ(report({"-x", "main"}), helper + own + use);
    EXPECT_EQ(report({"-f", "*", "-x", "Tool::*"}), mainLine + "  " + helper + "  " + own);
    EXPECT_EQ(report({"--file", "helper.h"}), helper + use);
    EXPECT_EQ(report({"--file", "lib/helper.h"}), helper + use);
    EXPECT_EQ(report({"--file", workspace.path("lib/helper.h")}), helper + use);
    EXPECT_EQ(report({"--file", "*.h", "-f", "helper"}), helper);
    EXPECT_EQ(report({"--exclude-file", "*.h"}), mainLine + "  " + own);
    EXPECT_EQ(report({"-f", "ow", "-f", "own"}), "calltrace: the pattern 'ow' matches nothing in ./two\n" + own);
    EXPECT_EQ(report({"-f", "nothing"}), "calltrace: the pattern 'nothing' matches nothing in ./two\n");
    EXPECT_EQ(report({"-f", "own", "-x", "own"}), "calltrace: the options leave no function of ./two\n");
    EXPECT_EQ(report({"-f", "own", "--file", "*.h"}), "calltrace: the options leave no function of ./two\n");
}

TEST_F(CommandLine, Limits) {
    NEEDS_TRACING;
    const auto report = [&](std::vector<std::string> options) {
        options.push_back("./program");
        return withoutAddresses(tool(options).err);
    };
    EXPECT_EQ(report({"-f", "shop::label"}), "shop::label(const char* text = \"0123456789\")   test.cpp:4\n");
    EXPECT_EQ(report({"-f", "shop::label", "--string", "10"}), "shop::label(const char* text = \"0123456789\")   test.cpp:4\n");
    EXPECT_EQ(report({"-f", "shop::label", "--string", "9"}), "shop::label(const char* text = \"012345678\"...)   test.cpp:4\n");
    EXPECT_EQ(report({"-f", "shop::label", "--string", "0"}), "shop::label(const char* text = \"\"...)   test.cpp:4\n");

    const std::string start = "sum(const int* values = ADDR -> ";
    const std::string end = ", int count = 12)   test.cpp:5\n";
    EXPECT_EQ(report({"-f", "sum"}), start + "1" + end);
    EXPECT_EQ(report({"-f", "sum", "--pointer-elements", "values=3"}), start + "[1, 2, 3]" + end);
    EXPECT_EQ(report({"-f", "sum", "--pointer-elements", "values=12"}), start + "[1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12]" + end);
    EXPECT_EQ(report({"-f", "sum", "--pointer-elements", "values=count"}), start + "[1, 2, 3, 4, 5, 6, 7, 8, ...]" + end);
    EXPECT_EQ(report({"-f", "sum", "--pointer-elements", "values=count", "--elements", "20"}),
              start + "[1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12]" + end);

    EXPECT_EQ(report({"-f", "nested", "--nesting", "0"}), "nested(Box* box = ADDR -> ...)   test.cpp:6\n");
    EXPECT_EQ(report({"-f", "nested", "--nesting", "1"}), "nested(Box* box = ADDR -> {...})   test.cpp:6\n");
    EXPECT_EQ(report({"-f", "nested", "--nesting", "4"}),
              "nested(Box* box = ADDR -> {size = 1, next = ADDR -> {size = 2, next = ADDR -> ...}})   test.cpp:6\n");
    EXPECT_EQ(report({"-f", "nested", "--nesting", "9"}),
              "nested(Box* box = ADDR -> {size = 1, next = ADDR -> {size = 2, next = ADDR -> {size = 3, next = nullptr}}})"
              "   test.cpp:6\n");

    EXPECT_EQ(report({"-f", "main", "-f", "down", "--depth", "0"}),
              "main(int argc = 1, char** argv = [\"./program\"])   test.cpp:8\n");
    EXPECT_EQ(report({"-f", "main", "-f", "down", "-d2", "-r"}),
              "main(int argc = 1, char** argv = [\"./program\"])   test.cpp:8\n  down(int n = 3)   test.cpp:7\n"
              "    down(int n = 2)   test.cpp:7\n    = 0\n  = 0\n= 0\n");
    EXPECT_EQ(report({"-f", "down", "--max-calls", "2"}), "down(int n = 3)   test.cpp:7\n  down(int n = 2)   test.cpp:7\n");
}

TEST_F(CommandLine, AppearanceOfTheText) {
    NEEDS_TRACING;
    EXPECT_EQ(tool({"-f", "shop::price", "--no-types", "./program"}).err,
              "shop::price(n = 4)   test.cpp:4\nshop::price(n = 5)   test.cpp:4\n");
    const RunResult colored = tool({"-r", "-f", "shop::price", "--max-calls", "1", "--color", "always", "./program"});
    EXPECT_EQ(colored.err, "\x1b[1mshop::price\x1b[0m(int n = \x1b[36m4\x1b[0m)   \x1b[2mtest.cpp:4\x1b[0m\n");
    EXPECT_FALSE(contains(tool({"--color=auto", "./program"}).err, "\x1b"));
    // The addresses are the same in every run, and those of the symbol table for a program with a fixed place.
    ASSERT_TRUE(compile(workspace, "test.cpp", "fixed", {"-g", "-no-pie"}));
    const RunResult symbols = run({"nm", workspace.path("fixed")});
    std::string address;
    for (const std::string& line : lines(symbols.out))
        if (contains(line, " T _Z3sumPKii")) address = line.substr(line.find_first_not_of('0'), line.find(' ') - line.find_first_not_of('0'));
    const RunResult shown = tool({"-f", "sum", "--addresses", "./fixed"});
    EXPECT_TRUE(contains(shown.err, "test.cpp:5   0x" + address + "\n")) << shown.err << address;
    EXPECT_EQ(shown.err, tool({"-f", "sum", "--addresses", "./fixed"}).err);
    EXPECT_EQ(tool({"--addresses", "./program"}).err, tool({"--addresses", "./program"}).err);
}

TEST_F(CommandLine, RandomAddressesOnRequest) {
    NEEDS_TRACING;
    std::ifstream setting("/proc/sys/kernel/randomize_va_space");
    int level = 0;
    if (!(setting >> level) || level == 0) GTEST_SKIP() << "the system does not arrange addresses at random";
    const auto one = tool({"--aslr", "--addresses", "-f", "sum", "./program"});
    const auto two = tool({"--aslr", "--addresses", "-f", "sum", "./program"});
    EXPECT_EQ(withoutAddresses(one.err), withoutAddresses(two.err));
    EXPECT_NE(one.err, two.err);
}

TEST_F(CommandLine, TableOfCalls) {
    NEEDS_TRACING;
    EXPECT_EQ(tool({"-c", "./program"}).err,
              "   calls  function       file\n"
              "       4  down           test.cpp:7\n"
              "       2  shop::price    test.cpp:4\n"
              "       1  main           test.cpp:8\n"
              "       1  nested         test.cpp:6\n"
              "       1  shop::label    test.cpp:4\n"
              "       1  sum            test.cpp:5\n");
    EXPECT_EQ(tool({"-c", "--json", "-f", "down", "./program"}).err,
              "{\"event\":\"count\",\"function\":\"down\",\"file\":\"test.cpp\",\"line\":7,\"calls\":4}\n");
    const auto timed = lines(tool({"-c", "--time", "./program"}).err);
    ASSERT_EQ(timed.size(), 7u);
    EXPECT_EQ(timed[0], "   calls     seconds  function       file");
    double inMain = 0;
    double inDown = 0;
    ASSERT_EQ(std::sscanf(timed[1].c_str(), " 4 %lf down", &inDown), 1) << timed[1];
    ASSERT_EQ(std::sscanf(timed[3].c_str(), " 1 %lf main", &inMain), 1) << timed[3];
    EXPECT_GT(inDown, 0);
    EXPECT_GT(inMain, inDown);
    // Also if the program does not end in the usual way.
    workspace.write("end.cpp", "#include <cstdlib>\n#include <unistd.h>\nvoid f() {}\n"
                               "int main(int argc, char**) { f(); if (argc > 1) _exit(4); std::abort(); }\n");
    ASSERT_TRUE(compile(workspace, "end.cpp", "end"));
    const std::string table = "   calls  function    file\n       1  f           end.cpp:3\n       1  main        end.cpp:4\n";
    const RunResult early = tool({"-c", "./end", "x"});
    EXPECT_EQ(early.status, 4);
    EXPECT_EQ(early.err, table);
    const RunResult aborted = tool({"-c", "./end"});
    EXPECT_EQ(aborted.status, 134);
    EXPECT_EQ(aborted.err, table);
}

TEST_F(CommandLine, WhereTheReportGoes) {
    NEEDS_TRACING;
    const RunResult toFile = tool({"-o", "report", "-f", "sum", "--no-types", "./program", "3"});
    EXPECT_EQ(toFile.status, 3);
    EXPECT_EQ(toFile.err, "");
    EXPECT_EQ(withoutAddresses(workspace.read("report")), "sum(values = ADDR -> 1, count = 12)   test.cpp:5\n");

    const std::string noSpace = "calltrace: the report could not be written completely: No space left on device\n";
    const RunResult full = tool({"-o", "/dev/full", "./program", "3"});
    EXPECT_EQ(full.status, 125);
    EXPECT_EQ(full.err, noSpace);
    const RunResult fullCount = tool({"-c", "-o", "/dev/full", "./program", "3"});
    EXPECT_EQ(fullCount.status, 125);
    EXPECT_EQ(fullCount.err, noSpace);

    expectFailure({"-o", "missing/report", "./program"}, 125, "calltrace: missing/report: No such file or directory\n");
    expectFailure({"-o", "./program", "./program"}, 125, "calltrace: ./program: the report would overwrite the program\n");
    EXPECT_EQ(tool({"./program", "3"}).status, 3);
}

TEST_F(CommandLine, ProgramRunsOnWithoutAReader) {
    NEEDS_TRACING;
    workspace.write("long.cpp", "#include <cstdio>\nvoid f(int) {}\nint main() { for (int i = 0; i < 3000; ++i) f(i); "
                                "std::FILE* out = std::fopen(\"finished\", \"w\"); std::fputs(\"yes\", out); std::fclose(out); }\n");
    ASSERT_TRUE(compile(workspace, "long.cpp", "long"));
    const RunResult result = run({"/bin/sh", "-c", "'" + toolPath() + "' ./long 2>&1 | head -n 1"},
                                 [&] { RunSettings s; s.directory = workspace.path(); return s; }());
    expectClean(result);
    EXPECT_EQ(result.out, "main()   long.cpp:3\n");
    EXPECT_EQ(workspace.read("finished"), "yes");
    // Nobody reads the message about it either, but the status still tells.
    const RunResult status = run({"/bin/sh", "-c", "{ '" + toolPath() + "' ./long 2>&1; echo $? > status; } | head -n 1"},
                                 [&] { RunSettings s; s.directory = workspace.path(); return s; }());
    expectClean(status);
    EXPECT_EQ(workspace.read("status"), "125\n");
}

TEST_F(CommandLine, ClosedStandardDescriptors) {
    NEEDS_TRACING;
    workspace.write("open.cpp", "#include <fcntl.h>\nint is(int n) { return fcntl(n, F_GETFD) >= 0; }\n"
                                "int main() { return is(0) + 2 * is(1) + 4 * is(2) + 8 * is(3) + 16 * is(4) + 32 * is(5) + 64 * is(6); }\n");
    ASSERT_TRUE(compile(workspace, "open.cpp", "open"));
    for (const std::vector<int>& closed : {std::vector<int>{}, std::vector<int>{0}, std::vector<int>{1}, std::vector<int>{0, 1, 2}}) {
        RunSettings settings;
        settings.directory = workspace.path();
        settings.closedDescriptors = closed;
        const int alone = run({"./open"}, settings).status;
        EXPECT_EQ(tool({"-o", "report", "./open"}, settings).status, alone);
        EXPECT_TRUE(contains(workspace.read("report"), "  is(int n = 6)"));
    }
}

TEST_F(CommandLine, ProcessNumberThatDoesNotExist) {
    NEEDS_TRACING;
    // The highest possible number is never in use.
    const RunResult result = tool({"-p", "2147483647"});
    EXPECT_EQ(result.status, 125);
    EXPECT_EQ(result.err, "calltrace: there is no process 2147483647 with a program\n");
}

TEST_F(CommandLine, TracingThatIsForbidden) {
    NEEDS_TRACING;
    // Starts another program in which the system call ptrace fails, as in many containers.
    workspace.write("forbid.cpp", R"(#include <cerrno>
#include <cstddef>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>
int main(int, char** argv) {
    sock_filter filter[] = {BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
                            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_ptrace, 0, 1),
                            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
                            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)};
    const sock_fprog program = {4, filter};
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) != 0) return 77;
    execv(argv[1], argv + 1);
    return 78;
}
)");
    ASSERT_TRUE(compile(workspace, "forbid.cpp", "forbid"));
    RunSettings settings;
    settings.directory = workspace.path();
    // If the tool was built with the address sanitizer: its search for leaks uses ptrace, too.
    settings.environment = {{"ASAN_OPTIONS", "detect_leaks=0"}};
    const RunResult result = run({"./forbid", toolPath(), "./program"}, settings);
    if (result.status == 77) GTEST_SKIP() << "this system has no filters for system calls";
    expectClean(result);
    EXPECT_EQ(result.status, 125);
    EXPECT_EQ(result.err, "calltrace: tracing is not permitted (ptrace: Operation not permitted); "
                          "in a container it needs --cap-add=SYS_PTRACE\n");
    EXPECT_EQ(run({"./forbid", toolPath(), "--list", "-f", "down", "./program"}, settings).out, "down   test.cpp:7\n");
}

TEST_F(CommandLine, FunctionsOfLibraries) {
    NEEDS_TRACING;
    workspace.write("lib.cpp", "extern \"C\" int inside(int n) { return n + 1; }\n"
                               "__attribute__((constructor)) static void loaded() { inside(1); }\n");
    workspace.write("later.cpp", "extern \"C\" int plugin(const char* text) { return text[0]; }\n");
    workspace.write("user.cpp", "#include <dlfcn.h>\nextern \"C\" int inside(int);\nint own(int n) { return inside(n); }\n"
                                "int main() {\n  own(5);\n  void* library = dlopen(\"./libplugin.so\", RTLD_NOW);\n"
                                "  auto function = reinterpret_cast<int (*)(const char*)>(dlsym(library, \"plugin\"));\n"
                                "  function(\"a\");\n  dlclose(library);\n  library = dlopen(\"./libplugin.so\", RTLD_NOW);\n"
                                "  function = reinterpret_cast<int (*)(const char*)>(dlsym(library, \"plugin\"));\n"
                                "  return function(\"b\") == 'b' ? 0 : 1;\n}\n");
    ASSERT_TRUE(compile(workspace, "lib.cpp", "libown.so", {"-g", "-shared", "-fPIC"}));
    ASSERT_TRUE(compile(workspace, "later.cpp", "libplugin.so", {"-g", "-shared", "-fPIC"}));
    ASSERT_TRUE(compile(workspace, "user.cpp", "user", {"-g", "-L.", "-lown", "-Wl,-rpath,$ORIGIN", "-ldl"}));
    EXPECT_EQ(tool({"./user"}).err, "main()   user.cpp:4\n  own(int n = 5)   user.cpp:3\n");
    const RunResult all = tool({"--libraries", "--file", "*.cpp", "-r", "./user"});
    EXPECT_EQ(all.status, 0);
    EXPECT_EQ(all.err, "loaded()   lib.cpp:2\n  inside(int n = 1)   lib.cpp:1\n  = 2\nmain()   user.cpp:4\n"
                       "  own(int n = 5)   user.cpp:3\n    inside(int n = 5)   lib.cpp:1\n    = 6\n  = 6\n"
                       "  plugin(const char* text = \"a\")   later.cpp:1\n  = 97\n"
                       "  plugin(const char* text = \"b\")   later.cpp:1\n  = 98\n= 0\n");
    EXPECT_EQ(tool({"--libraries", "-f", "plugin", "-f", "nothing", "./user"}).err,
              "plugin(const char* text = \"a\")   later.cpp:1\nplugin(const char* text = \"b\")   later.cpp:1\n"
              "calltrace: the pattern 'nothing' matched nothing\n");
}

}  // namespace
