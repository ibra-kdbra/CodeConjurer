// The command line tool: commands, exit statuses, files, and what happens when the surroundings fail.

#include "process.hpp"
#include "support.hpp"

#include <csignal>

#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifdef __linux__
#    include <linux/capability.h>
#    include <sys/prctl.h>
#endif

using test::content_of;
using test::Directory;
using test::put_file;
using test::Result;

namespace {

Result tool(std::vector<std::string> arguments, const std::string& input = "") {
    arguments.insert(arguments.begin(), JSONCONV);
    return test::run({std::move(arguments), input, {}, {}, false});
}

void expect(const Result& result, int status, const std::string& output, const std::string& errors = "") {
    EXPECT_EQ(result.status, status);
    EXPECT_EQ(result.output, output);
    EXPECT_EQ(result.errors, errors);
}

void expect_wrong_use(const std::vector<std::string>& arguments, const std::string& message) {
    const Result result = tool(arguments, "{}");
    expect(result, 2, "", "jsonconv: " + message + "\nTry \"jsonconv --help\".\n");
}

}  // namespace

TEST(Tool, Check) {
    const Directory directory;
    const std::string good = directory / "good.json";
    const std::string bad = directory / "bad.json";
    put_file(good, "{\"a\": 1}\n");
    put_file(bad, "{\"a\": 1,\n \"\xC3\xBC\" 2}\n");
    expect(tool({"check", good}), 0, "");
    expect(tool({"check", good, bad, good}), 1, "", bad + ":2:6: expected ':' but found '2'\n");
    expect(tool({"check"}, "[1]"), 0, "");
    expect(tool({"check", "-"}, "[1"), 1, "", "<stdin>:1:3: end of text inside an array\n");
    expect(tool({"check"}), 1, "", "<stdin>:1:1: the text has no value\n");
    const std::string missing = directory / "missing.json";
    expect(tool({"check", missing, bad}), 3, "",
           missing + ": cannot read the file: No such file or directory\n" + bad + ":2:6: expected ':' but found '2'\n");
    expect(tool({"check", directory.path()}), 3, "", directory.path().string() + ": cannot read the file: Is a directory\n");
}

TEST(Tool, Format) {
    const std::string text = "{\"b\":[1,{}],\"a\":\"\xC3\xBC\"}";
    expect(tool({"format"}, text), 0, "{\n  \"b\": [\n    1,\n    {}\n  ],\n  \"a\": \"\xC3\xBC\"\n}\n");
    expect(tool({"format", "--indent", "1", "--sort-keys", "--ascii"}, text), 0,
           "{\n \"a\": \"\\u00fc\",\n \"b\": [\n  1,\n  {}\n ]\n}\n");
    expect(tool({"format", "--indent=0"}, "[1]"), 0, "[\n1\n]\n");
    expect(tool({"format", "--tab"}, "[1]"), 0, "[\n\t1\n]\n");
    expect(tool({"format", "--one-line", "20"}, "{\"a\":[1,2]}"), 0, "{\n  \"a\": [1, 2]\n}\n");
    expect(tool({"format", "--html"}, "\"<\""), 0, "\"\\u003c\"\n");
    expect(tool({"format"}, "[1"), 1, "", "<stdin>:1:3: end of text inside an array\n");
}

TEST(Tool, Compact) {
    expect(tool({"compact"}, " { \"b\" : [ 1 , 2.0 ] , \"a\" : null } \n"), 0, "{\"b\":[1,2.0],\"a\":null}\n");
    expect(tool({"compact", "--sort-keys", "--ascii"}, "{\"b\":1,\"a\":\"\xC3\xBC\"}"), 0, "{\"a\":\"\\u00fc\",\"b\":1}\n");
}

TEST(Tool, Get) {
    const std::string text = R"({"users":[{"name":"Ada\n\"L\"","born":1815}],"a/b":2})";
    expect(tool({"get", "/users/0/name"}, text), 0, "\"Ada\\n\\\"L\\\"\"\n");
    expect(tool({"get", "--raw", "/users/0/name"}, text), 0, "Ada\n\"L\"\n");
    expect(tool({"get", "--raw", "/users/0/born"}, text), 0, "1815\n");
    expect(tool({"get", "/a~1b"}, text), 0, "2\n");
    expect(tool({"get", ""}, "[ ]"), 0, "[]\n");
    expect(tool({"get", "/users", "--one-line=80"}, R"({"users":[1,2]})"), 0, "[1, 2]\n");
    expect(tool({"get", "/users/1"}, text), 1, "", "<stdin>: /users/1: no such item in an array of 1\n");
    expect(tool({"get", "/none"}, text), 1, "", "<stdin>: /none: no such member\n");
    expect(tool({"get", "/users/0/born/x"}, text), 1, "",
           "<stdin>: /users/0/born: expected array or object, found integer\n");
    expect(tool({"get", "users"}, text), 2, "", "jsonconv: \"users\" is not a path: it must be empty or begin with '/'\n");
}

TEST(Tool, Set) {
    expect(tool({"set", "/a", "[1,2]", "--indent=1"}, "{\"a\":0,\"b\":1}"), 0, "{\n \"a\": [\n  1,\n  2\n ],\n \"b\": 1\n}\n");
    expect(tool({"set", "/list/-", "3"}, "{\"list\":[]}"), 0, "{\n  \"list\": [\n    3\n  ]\n}\n");
    expect(tool({"set", "", "5"}, "{}"), 0, "5\n");
    expect(tool({"set", "", "--string", "a \"b\""}, "{}"), 0, "\"a \\\"b\\\"\"\n");
    expect(tool({"set", "/x/y", "1"}, "{}"), 1, "", "<stdin>: /x: no such member\n");
    expect(tool({"set", "/x", "text"}, "{}"), 1, "", "VALUE:1:2: expected the word 'true' but found 'e'\n");
    expect(tool({"set", "/x", "--string", "\xFF"}, "{}"), 1, "",
           "VALUE: the string is not UTF-8: byte 0xFF at offset 0\n");
    expect(tool({"set", "x", "1"}, "not even JSON"), 2, "",
           "jsonconv: \"x\" is not a path: it must be empty or begin with '/'\n");
}

TEST(Tool, ValuesThatBeginWithAMinus) {
    expect(tool({"set", "--", "/offset", "-5"}, "{}"), 0, "{\n  \"offset\": -5\n}\n");
    expect(tool({"set", "--string", "/x", "--", "--tab"}, "{}"), 0, "{\n  \"x\": \"--tab\"\n}\n");
    expect_wrong_use({"set", "/offset", "-5"},
                     "unknown option \"-5\"; an argument that begins with '-' goes after \"--\"");
    const Directory directory;
    put_file(directory / "-file", "[1]");
    expect(test::run({{JSONCONV, "compact", "--", "-file"}, "", directory.path(), {}, false}), 0, "[1]\n");
}

TEST(Tool, Remove) {
    expect(tool({"remove", "/a"}, "{\"a\":1,\"b\":2}"), 0, "{\n  \"b\": 2\n}\n");
    expect(tool({"remove", "/0"}, "[1,2]"), 0, "[\n  2\n]\n");
    expect(tool({"remove", ""}, "[1,2]"), 0, "null\n");
    expect(tool({"remove", "/5"}, "[1,2]"), 1, "", "<stdin>: /5: no such item in an array of 2\n");
}

TEST(Tool, Convert) {
    expect(tool({"convert", "--from", "jsonl", "--to", "json", "--one-line=80"}, "1\n\n[2]\n"), 0,
           "[\n  1,\n  [2]\n]\n");
    expect(tool({"convert", "--from", "json", "--to", "jsonl"}, "[1,{\"a\":[2]}]"), 0, "1\n{\"a\":[2]}\n");
    expect(tool({"convert", "--from", "csv", "--to", "jsonl"}, "a,b\n1,\"x,y\"\n"), 0, "{\"a\":\"1\",\"b\":\"x,y\"}\n");
    expect(tool({"convert", "--from", "csv", "--to", "jsonl", "--numbers"}, "a,b\n1,x\n"), 0, "{\"a\":1,\"b\":\"x\"}\n");
    expect(tool({"convert", "--from=json", "--to=csv"}, "[{\"a\":1},{\"b\":\"x\\ny\"}]"), 0, "a,b\r\n1,\r\n,\"x\ny\"\r\n");
    expect(tool({"convert", "--from=json", "--to=json", "--indent=1"}, "[1]"), 0, "[\n 1\n]\n");

    expect(tool({"convert", "--from", "csv", "--to", "jsonl", "--numbers"}, "a\n18446744073709551616\n"), 0,
           "{\"a\":1.8446744073709552e+19}\n");
    expect(tool({"convert", "--from", "csv", "--to", "jsonl", "--numbers", "--exact-integers"}, "a\n18446744073709551616\n"),
           1, "", "<stdin>:2:1: number out of range: the integer needs more than 64 bits\n");
    expect(tool({"convert", "--from", "json", "--to", "jsonl", "--ascii", "--sort-keys"}, "[{\"b\":1,\"\xC3\xBC\":2,\"a\":3}]"), 0,
           "{\"a\":3,\"b\":1,\"\\u00fc\":2}\n");

    expect(tool({"convert", "--from", "jsonl", "--to", "json"}, "1\n2\nx\n"), 1, "",
           "<stdin>:3:1: expected a value but found 'x'\n");
    expect(tool({"convert", "--from=json", "--to=jsonl"}, "{}"), 1, "", "<stdin>: expected array, found object\n");
    expect(tool({"convert", "--from=json", "--to=csv"}, "[{\"a\":[1]}]"), 1, "",
           "<stdin>: /0/a: expected a value without parts, found array\n");
    expect(tool({"convert", "--from=csv", "--to=json"}, "a,b\n1\n"), 1, "",
           "<stdin>:2:1: expected 2 fields, as in the first line, but found 1\n");
}

TEST(Tool, Equal) {
    const Directory directory;
    const std::string left = directory / "left";
    const std::string right = directory / "right";
    put_file(left, "{\"a\":[1,2],\"b\":1}");
    put_file(right, "{\"b\":1.0,\"a\":[1,2]}");
    expect(tool({"equal", left, right}), 0, "");
    expect(tool({"equal", left, "-"}, "{\"a\":[1,3],\"b\":2}"), 1, "/a/1\n");
    expect(tool({"equal", "-", right}, "[]"), 1, "\n");
    expect(tool({"equal", left, "-"}, "[1"), 1, "", "<stdin>:1:3: end of text inside an array\n");
    expect(tool({"equal", left, directory / "none"}), 3, "",
           std::string(directory / "none") + ": cannot read the file: No such file or directory\n");
}

TEST(Tool, HelpAndVersion) {
    const Result help = tool({"--help"});
    EXPECT_EQ(help.status, 0);
    EXPECT_EQ(help.errors, "");
    for (const char* const word : {"check", "format", "compact", "get", "set", "remove", "convert", "equal", "--max-depth",
                                   "--repeated-keys", "--in-place", "--raw", "Exit status"}) {
        EXPECT_NE(help.output.find(word), std::string::npos) << word;
    }
    EXPECT_EQ(tool({"get", "--help"}).output, help.output);
    EXPECT_EQ(tool({"-h"}).output, help.output);
    expect(tool({"--version"}), 0, "jsonconv " + std::string(json::version()) + "\n");
}

TEST(Tool, WrongUse) {
    expect_wrong_use({}, "no command");
    expect_wrong_use({"frobnicate"}, "unknown command \"frobnicate\"");
    expect_wrong_use({"format", "--frobnicate"},
                     "unknown option \"--frobnicate\"; an argument that begins with '-' goes after \"--\"");
    expect_wrong_use({"--tab", "format"}, "the command goes in front of the option --tab");
    expect_wrong_use({"check", "--tab"}, "check has no option --tab");
    expect_wrong_use({"compact", "--indent", "2"}, "compact has no option --indent");
    expect_wrong_use({"format", "--raw"}, "format has no option --raw");
    expect_wrong_use({"format", "--indent"}, "--indent needs a value");
    expect_wrong_use({"format", "--indent", "x"}, "--indent needs a whole number from 0 to 100, not \"x\"");
    expect_wrong_use({"format", "--indent", "101"}, "--indent needs a whole number from 0 to 100, not \"101\"");
    expect_wrong_use({"format", "--indent", "-1"}, "--indent needs a whole number from 0 to 100, not \"-1\"");
    expect_wrong_use({"format", "--max-depth", "99999999999999999999999"},
                     "--max-depth needs a whole number, not \"99999999999999999999999\"");
    expect_wrong_use({"format", "--tab=1"}, "--tab takes no value");
    expect_wrong_use({"format", "a", "b"}, "format: unexpected argument \"b\"");
    expect_wrong_use({"get"}, "get: something is missing after the command");
    expect_wrong_use({"set", "/a"}, "set: something is missing after the command");
    expect_wrong_use({"equal", "a"}, "equal: something is missing after the command");
    expect_wrong_use({"equal", "-", "-"}, "equal: only one of the files can be standard input");
    expect_wrong_use({"convert", "--from", "json"}, "convert: --from and --to are needed");
    expect_wrong_use({"convert", "--from", "xml", "--to", "json"}, "--from needs json, jsonl or csv, not \"xml\"");
    expect_wrong_use({"convert", "--from=json", "--to=csv", "--numbers"}, "convert: --numbers goes with --from csv");
    expect_wrong_use({"convert", "--from=json", "--to=csv", "--ascii"}, "convert: --ascii has no effect with --to csv");
    expect_wrong_use({"convert", "--from=json", "--sort-keys", "--to=csv"}, "convert: --sort-keys has no effect with --to csv");
    expect_wrong_use({"convert", "--indent", "1", "--from=json", "--to=jsonl"}, "convert: --indent has no effect with --to jsonl");
    expect_wrong_use({"check", "--repeated-keys", "all"}, "--repeated-keys needs last, first or error, not \"all\"");
    expect_wrong_use({"format", "--in-place"}, "format: --in-place needs a file");
    expect_wrong_use({"format", "--in-place", "-"}, "format: --in-place needs a file");
    expect_wrong_use({"set", "--in-place", "/a", "1"}, "set: --in-place needs a file");
    expect_wrong_use({"format", "--in-place", "-o", "x", "y"}, "format: --in-place and --output exclude each other");
}

TEST(Tool, ReadingOptions) {
    expect(tool({"compact", "--comments", "--trailing-commas"}, "[1, /* two */ 2,] // end"), 0, "[1,2]\n");
    expect(tool({"check", "--comments"}, "[1,]"), 1, "", "<stdin>:1:4: expected a value but found ']'\n");
    expect(tool({"compact", "--lone-surrogates"}, R"(["\ud800"])"), 0, "[\"\xEF\xBF\xBD\"]\n");
    expect(tool({"compact"}, R"({"a":1,"b":2,"a":3})"), 0, "{\"a\":3,\"b\":2}\n");
    expect(tool({"compact", "--repeated-keys=first"}, R"({"a":1,"b":2,"a":3})"), 0, "{\"a\":1,\"b\":2}\n");
    expect(tool({"compact", "--repeated-keys", "last"}, R"({"a":1,"a":3})"), 0, "{\"a\":3}\n");
    expect(tool({"check", "--repeated-keys=error"}, R"({"a":1,"a":3})"), 1, "",
           "<stdin>:1:8: the member name \"a\" is repeated\n");
    expect(tool({"check", "--max-depth", "1"}, "[[1]]"), 1, "", "<stdin>:1:2: more than 1 levels of arrays and objects\n");
    expect(tool({"check", "--exact-integers"}, "18446744073709551616"), 1, "",
           "<stdin>:1:1: number out of range: the integer needs more than 64 bits\n");
    const std::string deep = std::string(5000, '[') + std::string(5000, ']');
    expect(tool({"check"}, deep), 1, "", "<stdin>:1:1001: more than 1000 levels of arrays and objects\n");
    expect(tool({"compact", "--max-depth=5000"}, deep), 0, deep + "\n");
}

TEST(Tool, OutputToAFile) {
    const Directory directory;
    const std::string source = directory / "in.json";
    const std::string target = directory / "out.json";
    put_file(source, "[1, 2]");
    expect(tool({"compact", source, "-o", target}), 0, "");
    EXPECT_EQ(content_of(target), "[1,2]\n");
    expect(tool({"compact", "--output=" + target}, "[3]"), 0, "");
    EXPECT_EQ(content_of(target), "[3]\n");
    expect(tool({"compact", "-o", "-"}, "[3]"), 0, "[3]\n");
    // Invalid input leaves the old file.
    expect(tool({"compact", "-o", target}, "[3"), 1, "", "<stdin>:1:3: end of text inside an array\n");
    EXPECT_EQ(content_of(target), "[3]\n");
    expect(tool({"compact", source, "-o", directory / "none/x"}), 3, "",
           std::string(directory / "none/x") + ": cannot write the file: No such file or directory\n");
    EXPECT_EQ(directory.entries(), 2U);
}

TEST(Tool, OutputToAFileThatIsOpenAlready) {
    if (!std::filesystem::exists("/dev/stdout")) {
        GTEST_SKIP() << "there is no /dev/stdout";
    }
    // Standard output is a file without a name here.
    expect(tool({"compact", "-o", "/dev/stdout"}, "[1, 2]"), 0, "[1,2]\n");
    const Directory directory;
    put_file(directory / "log", "old\n");
    // The shell knows the path of the tool as $0, whatever characters are in it.
    const std::string commands = "(echo before; echo '[1, 2]' | \"$0\" compact -o /dev/stdout; echo after) >> log";
    expect(test::run({{"sh", "-c", commands, JSONCONV}, "", directory.path(), {}, false}), 0, "");
    EXPECT_EQ(content_of(directory / "log"), "old\nbefore\n[1,2]\nafter\n");
}

TEST(Tool, InPlace) {
    const Directory directory;
    const std::string file = directory / "a.json";
    put_file(file, "{\"a\": 1}");
    ASSERT_EQ(::chmod(file.c_str(), 0640), 0);
    std::filesystem::create_symlink("a.json", directory / "link");
    expect(tool({"set", "--in-place", "/b", "[]", directory / "link"}), 0, "");
    EXPECT_EQ(content_of(file), "{\n  \"a\": 1,\n  \"b\": []\n}\n");
    EXPECT_TRUE(std::filesystem::is_symlink(directory / "link"));
    struct stat status {};
    ASSERT_EQ(::stat(file.c_str(), &status), 0);
    EXPECT_EQ(status.st_mode & 07777U, 0640U);
    expect(tool({"compact", "--in-place", file}), 0, "");
    EXPECT_EQ(content_of(file), "{\"a\":1,\"b\":[]}\n");
    put_file(file, "{\"a\": }");
    expect(tool({"format", "--in-place", file}), 1, "", file + ":1:7: expected a value but found '}'\n");
    EXPECT_EQ(content_of(file), "{\"a\": }");
    expect(tool({"remove", "--in-place", "/x", file}), 1, "", file + ":1:7: expected a value but found '}'\n");
    EXPECT_EQ(directory.entries(), 2U);
}

TEST(Tool, DiskFullWhileReplacingAFile) {
    const Directory directory;
    const std::string file = directory / "a.json";
    const std::string content = "[" + std::string(10000, ' ') + "\"" + std::string(5000, 'x') + "\"]";
    put_file(file, content);
    const Result result = test::run({{JSONCONV, "format", "--in-place", file}, "", {},
                                     [] {
                                         ::signal(SIGXFSZ, SIG_IGN);
                                         const struct rlimit limit {1000, 1000};
                                         return ::setrlimit(RLIMIT_FSIZE, &limit) == 0;
                                     },
                                     false});
    expect(result, 3, "", file + ": cannot write the file: File too large\n");
    EXPECT_EQ(content_of(file), content);
    EXPECT_EQ(directory.entries(), 1U);
}

#ifdef __linux__

TEST(Tool, InPlaceInAProtectedDirectory) {
    const Directory directory;
    const std::string file = directory / "a.json";
    put_file(file, "[ ]");
    std::filesystem::permissions(directory.path(), std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
    const Result result = test::run({{JSONCONV, "format", "--in-place", file}, "", {},
                                     [] {
                                         // Permission bits do not stop the administrator, unless a program is
                                         // started without this ability.
                                         return ::geteuid() != 0 || ::prctl(PR_CAPBSET_DROP, CAP_DAC_OVERRIDE) == 0;
                                     },
                                     false});
    std::filesystem::permissions(directory.path(), std::filesystem::perms::owner_all);
    if (result.status == 77) {
        GTEST_SKIP() << "the abilities of the administrator cannot be given up here";
    }
    expect(result, 3, "", file + ": cannot write the file: Permission denied\n");
    EXPECT_EQ(content_of(file), "[ ]");
}

TEST(Tool, FullDevice) {
    expect(tool({"format", "-o", "/dev/full"}, "[1]"), 3, "", "/dev/full: cannot write the file: No space left on device\n");
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{JSONCONV, "format"}, {JSONCONV, "--help"}, {JSONCONV, "equal", "-", "/dev/null"}}) {
        const Result result = test::run({arguments, arguments.size() > 3 ? "" : "[1]", {},
                                         [] {
                                             const int full = ::open("/dev/full", O_WRONLY);
                                             return ::dup2(full, STDOUT_FILENO) == STDOUT_FILENO;
                                         },
                                         false});
        if (arguments.size() > 3) {
            EXPECT_EQ(result.status, 1);  // an empty text is no value; there is no output that could fail
            continue;
        }
        EXPECT_EQ(result.status, 3);
        EXPECT_NE(result.errors.find("cannot write standard output: No space left on device\n"), std::string::npos)
            << result.errors;
    }
}

#endif

TEST(Tool, ClosedPipe) {
    // More than fits into a pipe, for a reader that is gone.
    const std::string text = test::many_objects(20000);
    for (const bool ignore_signal : {false, true}) {
        const Result result = test::run({{JSONCONV, "format"}, text, {},
                                         [ignore_signal] {
                                             ::signal(SIGPIPE, ignore_signal ? SIG_IGN : SIG_DFL);
                                             int ends[2];
                                             return ::pipe(ends) == 0 && ::close(ends[0]) == 0 &&
                                                    ::dup2(ends[1], STDOUT_FILENO) == STDOUT_FILENO;
                                         },
                                         false});
        EXPECT_EQ(result.status, ignore_signal ? 3 : 128 + SIGPIPE);
        EXPECT_EQ(result.errors, "");
    }
    const Directory directory;
    put_file(directory / "big.json", text);
    const Result shell = test::run({{"sh", "-c", "\"$0\" format big.json | head -1", JSONCONV}, "", directory.path(), {}, false});
    expect(shell, 0, "[\n");
}

TEST(Tool, StandardStreamsThatAreClosed) {
    const Result no_input = test::run({{JSONCONV, "format"}, "", {}, [] { return ::close(STDIN_FILENO) == 0; }, false});
    expect(no_input, 3, "", "<stdin>: cannot read standard input: Bad file descriptor\n");
    const Result no_output = test::run({{JSONCONV, "format"}, "[1]", {}, [] { return ::close(STDOUT_FILENO) == 0; }, false});
    expect(no_output, 3, "", "<stdout>: cannot write standard output: Bad file descriptor\n");
}

TEST(Tool, StrangeFileNamesDoNotDisturbTheTerminal) {
    const Directory directory;
    const std::string name = "a\x1B[31m\n";
    put_file(directory / name, "[");
    const Result result = test::run({{JSONCONV, "check", name}, "", directory.path(), {}, false});
    expect(result, 1, "", "a\\u001b[31m\\u000a:1:2: end of text inside an array\n");
}
