// The program jsteps itself: commands, options, exit statuses and streams.
#include "support.h"

#include <gtest/gtest.h>

#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <sstream>
#include <sys/wait.h>
#include <unistd.h>

namespace jsteps::testing {
namespace {

namespace fs = std::filesystem;

class CommandLine : public ::testing::Test {
protected:
    void SetUp() override {
        char name[] = "/tmp/jsteps-test-XXXXXX";
        ASSERT_NE(::mkdtemp(name), nullptr);
        folder = name;
    }
    void TearDown() override { fs::remove_all(folder); }

    std::string path(const std::string& name) const { return (folder / name).string(); }

    // Runs jsteps in the folder of the test. `output` replaces its standard output.
    Outcome jsteps(std::vector<std::string> arguments, const std::string& input = "", const std::string& output = "") const {
        const std::string in = path("stdin"), out = output.empty() ? path("stdout") : output, err = path("stderr");
        writeWholeFile(in, input);
        const pid_t child = ::fork();
        if (child == 0) {
            const int files[] = {::open(in.c_str(), O_RDONLY), ::open(out.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600),
                                 ::open(err.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600)};
            for (int i = 0; i < 3; ++i) {
                if (files[i] < 0 || ::dup2(files[i], i) < 0) {
                    ::_exit(120);
                }
            }
            std::vector<char*> words;
            std::string program = JSTEPS_PROGRAM;
            words.push_back(program.data());
            for (std::string& argument : arguments) {
                words.push_back(argument.data());
            }
            words.push_back(nullptr);
            if (::chdir(folder.c_str()) == 0) {
                ::execv(JSTEPS_PROGRAM, words.data());
            }
            ::_exit(121);
        }
        int status = 0;
        EXPECT_EQ(::waitpid(child, &status, 0), child);
        EXPECT_FALSE(WIFSIGNALED(status)) << "ended by signal " << WTERMSIG(status);
        return {WEXITSTATUS(status), output.empty() ? readWholeFile(out) : "", readWholeFile(err)};
    }

    fs::path folder;
};

TEST_F(CommandLine, RunsAFileInEveryWay) {
    writeWholeFile(path("a.js"), "console.log('hello', 6 * 7);\n");
    for (const std::vector<std::string>& arguments : std::vector<std::vector<std::string>>{
             {"a.js"}, {"run", "a.js"}, {"interpret", "a.js"}, {"--seed", "1", "a.js"}, {"run", "--", "a.js"}}) {
        EXPECT_EQ(jsteps(arguments), (Outcome{0, "hello 42\n", ""}));
    }
    EXPECT_EQ(jsteps({"check", "a.js"}), (Outcome{0, "", ""}));
}

TEST_F(CommandLine, PassesProgramsFromStepToStep) {
    writeWholeFile(path("a.js"), "function f(x) {\n  return x * 2;\n}\nconsole.log(f(21));\nnull.x;\n");
    const std::string report = "a.js:5:6: TypeError: Cannot read properties of null (reading 'x')\n";
    const Outcome direct = jsteps({"run", "a.js"});
    EXPECT_EQ(direct, (Outcome{1, "42\n", report + "    null.x;\n         ^\n    in <program> at a.js:5:6\n"}));
    const Outcome loaded{1, "42\n", report + "    in <program> at a.js:5:6\n"};

    EXPECT_EQ(jsteps({"compile", "a.js", "-o", "a.jsa"}), (Outcome{0, "", ""}));
    EXPECT_EQ(jsteps({"compile", "a.js"}).output, readWholeFile(path("a.jsa")));
    EXPECT_EQ(jsteps({"exec", "a.jsa"}), loaded);
    EXPECT_EQ(jsteps({"assemble", "a.jsa", "-o", "a.jsb"}), (Outcome{0, "", ""}));
    EXPECT_EQ(jsteps({"exec", "a.jsb"}), loaded);
    EXPECT_EQ(jsteps({"compile", "--binary", "-o", "direct.jsb", "a.js"}).status, 0);
    EXPECT_TRUE(readWholeFile(path("a.jsb")) == readWholeFile(path("direct.jsb")));
    EXPECT_EQ(jsteps({"disasm", "a.jsb", "-o", "again.jsa"}).status, 0);
    EXPECT_EQ(jsteps({"disasm", "a.jsb"}).output, readWholeFile(path("again.jsa")));
    EXPECT_EQ(jsteps({"assemble", "again.jsa", "-o", "-"}).output, readWholeFile(path("a.jsb")));
}

TEST_F(CommandLine, RunsAssemblyWithoutNamesAndPositions) {
    writeWholeFile(path("a.jsa"), "function f0\n    append r0, 1\n    return 1\n");
    const Outcome wanted{1, "", "a.jsa: TypeError: faulty bytecode: the register holds no array\n    in (anonymous function)\n"};
    EXPECT_EQ(jsteps({"exec", "a.jsa"}), wanted);
    EXPECT_EQ(jsteps({"assemble", "a.jsa", "-o", "a.jsb"}).status, 0);
    EXPECT_EQ(jsteps({"exec", "a.jsb"}).messages, "a.jsb" + wanted.messages.substr(5));
}

TEST_F(CommandLine, ReadsTextAndStandardInput) {
    EXPECT_EQ(jsteps({"run", "-e", "console.log(1)"}), (Outcome{0, "1\n", ""}));
    EXPECT_EQ(jsteps({"-e", "console.log(1)"}), (Outcome{0, "1\n", ""}));
    EXPECT_EQ(jsteps({"-"}, "console.log(2)"), (Outcome{0, "2\n", ""}));
    EXPECT_EQ(jsteps({"interpret", "-"}, "a b"), (Outcome{3, "", "<stdin>:1:3: SyntaxError: unexpected name 'b'\n    a b\n      ^\n"}));
    EXPECT_EQ(jsteps({"-e", ""}), (Outcome{0, "", ""}));
    EXPECT_EQ(jsteps({"check", "-e", "@"}).messages, "<text>:1:1: SyntaxError: unexpected character '@'\n    @\n    ^\n");
    // A NUL byte does not end the text.
    EXPECT_EQ(jsteps({"-"}, std::string("console.log('a\0b'.length)", 25)).output, "3\n");
    writeWholeFile(path("-odd.js"), "console.log('odd')");
    EXPECT_EQ(jsteps({"--", "-odd.js"}).output, "odd\n");
    EXPECT_EQ(jsteps({"./-odd.js"}).output, "odd\n");
}

TEST_F(CommandLine, ShowsTokensAndTrees) {
    EXPECT_EQ(jsteps({"tokens", "-e", "a"}).output, "1:1     name       \"a\"\n1:2     end\n");
    EXPECT_EQ(jsteps({"tokens", "--json", "-e", "a"}).output,
              "[\n{\"kind\":\"name\",\"text\":\"a\",\"value\":null,\"line\":1,\"column\":1},\n"
              "{\"kind\":\"end\",\"text\":\"\",\"value\":null,\"line\":1,\"column\":2}\n]\n");
    EXPECT_EQ(jsteps({"ast", "-e", ";"}).output, "Program  @1:1\n  Empty  @1:1\n");
    EXPECT_EQ(jsteps({"ast", "-e", ";", "--json"}).output.substr(0, 17), "{\"type\":\"Program\"");
    // The tokens before the fault are still useful.
    const Outcome faulty = jsteps({"tokens", "-e", "a 'b"});
    EXPECT_EQ(faulty.status, 3);
    EXPECT_NE(faulty.output.find("\"a\""), std::string::npos);
    EXPECT_NE(faulty.messages.find("this string is never closed"), std::string::npos);
}

TEST_F(CommandLine, ExplainsItself) {
    EXPECT_EQ(jsteps({"--version"}), (Outcome{0, "jsteps " JSTEPS_VERSION "\n", ""}));
    const Outcome help = jsteps({"help"});
    EXPECT_EQ(help.status, 0);
    EXPECT_EQ(jsteps({"--help"}), help);
    EXPECT_EQ(jsteps({"-h"}), help);
    for (const std::string command : {"run", "interpret", "check", "tokens", "ast", "compile", "assemble", "disasm", "exec", "bench", "help"}) {
        EXPECT_NE(help.output.find("\n  " + command + " "), std::string::npos) << command;
        const Outcome one = jsteps({"help", command});
        EXPECT_EQ(one.status, 0);
        EXPECT_EQ(one.output.find("Usage: jsteps " + command + " "), 0u) << one;
        EXPECT_EQ(jsteps({command, "--help"}), one);
    }
}

TEST_F(CommandLine, RefusesWrongUse) {
    const std::vector<std::pair<std::vector<std::string>, std::string>> cases = {
        {{}, "a command or a file is missing"},
        {{"run"}, "the name of the file is missing"},
        {{"fly"}, "cannot read fly: No such file or directory"},
        {{"help", "fly"}, "there is no command fly"},
        {{"run", "--fly", "a.js"}, "unknown option --fly"},
        {{"run", "-x"}, "unknown option -x"},
        {{"run", "a.js", "b.js"}, "too many arguments, 'b.js' is not expected"},
        {{"fly", "a.js"}, "'fly' is no command, and only one file can be run"},
        {{"run", "a.js", "-e", "1"}, "either a file or -e can be given, not both"},
        {{"--trace", "interpret", "a.js"}, "the command interpret has to stand in front of all options"},
        {{"--trace", "interpret", "-e", "1"}, "the command interpret has to stand in front of all options"},
        {{"run", "-e"}, "-e needs a value: TEXT"},
        {{"tokens", "--trace", "-e", "1"}, "the command tokens has no option --trace"},
        {{"run", "--json", "-e", "1"}, "the command run has no option --json"},
        {{"run", "--trace=1", "-e", "1"}, "--trace takes no value"},
        {{"--max-steps", "ten", "-e", "1"}, "'ten' is no whole number from 0 to 18446744073709551615 for --max-steps"},
        {{"--max-steps", "-1", "-e", "1"}, "'-1' is no whole number from 0 to 18446744073709551615 for --max-steps"},
        {{"--max-steps", "", "-e", "1"}, "'' is no whole number from 0 to 18446744073709551615 for --max-steps"},
        {{"--max-steps=18446744073709551616", "-e", "1"},
         "'18446744073709551616' is no whole number from 0 to 18446744073709551615 for --max-steps"},
        {{"--max-call-depth", "4294967296", "-e", "1"}, "'4294967296' is no whole number from 0 to 4294967295 for --max-call-depth"},
        {{"--max-memory", "1T", "-e", "1"}, "'1T' is no whole number from 0 to 18446744073709551615 for --max-memory"},
        {{"--max-memory", "M", "-e", "1"}, "'' is no whole number from 0 to 17592186044415 for --max-memory"},
        {{"assemble", "a.jsa"}, "the option -o with the name of the result is missing"},
        {{"compile", "-e", "1", "-o", ""}, "-o needs the name of a file"},
        {{"bench", "--rounds", "0"}, "--rounds needs at least 1"},
        {{"--version", "x"}, "nothing can follow after --version"},
    };
    for (const auto& [arguments, message] : cases) {
        const Outcome outcome = jsteps(arguments);
        EXPECT_EQ(outcome.status, 2) << message;
        EXPECT_EQ(outcome.output, "");
        EXPECT_EQ(outcome.messages.substr(0, outcome.messages.find('\n')), "jsteps: " + message);
    }
}

TEST_F(CommandLine, ReportsFilesThatCannotBeUsed) {
    EXPECT_EQ(jsteps({"run", "none.js"}), (Outcome{2, "", "jsteps: cannot read none.js: No such file or directory\n"}));
    EXPECT_EQ(jsteps({"run", "."}), (Outcome{2, "", "jsteps: cannot read .: Is a directory\n"}));
    writeWholeFile(path("a.js"), "1;");
    EXPECT_EQ(jsteps({"compile", "a.js", "-o", "no/such/folder"}).messages,
              "jsteps: cannot write to no/such/folder: No such file or directory\n");
    EXPECT_EQ(jsteps({"compile", "a.js", "-o", "."}).status, 2);
    // A faulty program does not damage the result of the last one.
    writeWholeFile(path("out.jsa"), "old");
    EXPECT_EQ(jsteps({"compile", "-e", "a b", "-o", "out.jsa"}).status, 3);
    EXPECT_EQ(readWholeFile(path("out.jsa")), "old");
    if (::geteuid() != 0) {
        fs::permissions(path("a.js"), fs::perms::none);
        EXPECT_EQ(jsteps({"run", "a.js"}).messages, "jsteps: cannot read a.js: Permission denied\n");
    }
}

TEST_F(CommandLine, DoesNotOverwriteItsInput) {
    writeWholeFile(path("a.js"), "1;");
    fs::create_symlink("a.js", path("link"));
    for (const std::string target : {"a.js", "./a.js", "link"}) {
        EXPECT_EQ(jsteps({"compile", "a.js", "-o", target}),
                  (Outcome{2, "", "jsteps: " + target + " is the input, it is not overwritten\n"}));
    }
    EXPECT_EQ(readWholeFile(path("a.js")), "1;");
    EXPECT_EQ(jsteps({"compile", "a.js", "-o", "a.jsa"}).status, 0);
    const std::string assembly = readWholeFile(path("a.jsa"));
    EXPECT_EQ(jsteps({"assemble", "a.jsa", "-o", "a.jsa"}).status, 2);
    EXPECT_EQ(readWholeFile(path("a.jsa")), assembly);
}

TEST_F(CommandLine, NoticesFailingOutput) {
    if (!fs::exists("/dev/full")) {
        GTEST_SKIP() << "there is no /dev/full";
    }
    const std::string much = "for (let i = 0; i < 100000; i++) console.log(i);";
    for (const std::vector<std::string>& arguments : std::vector<std::vector<std::string>>{
             {"-e", "console.log(1)"}, {"-e", much}, {"interpret", "-e", much}, {"help"}, {"--version"}, {"tokens", "-e", "1"},
             {"ast", "-e", "1"}, {"compile", "-e", "1"}, {"bench", "--rounds", "1", "stdin"},
             {"-e", "try { " + much + " } catch (e) {} finally { }"}}) {
        const Outcome outcome = jsteps(arguments, "1", "/dev/full");
        EXPECT_EQ(outcome.status, 2) << arguments[0];
        EXPECT_EQ(outcome.messages, "jsteps: cannot write to standard output: No space left on device\n");
    }
    EXPECT_EQ(jsteps({"compile", "-e", "1", "-o", "/dev/full"}).status, 2);
}

TEST_F(CommandLine, NoticesAClosedPipe) {
    // The reader ends at once, long before all lines are written.
    const std::string command = std::string("\"") + JSTEPS_PROGRAM + "\" -e 'for (;;) console.log(1)' 2>\"" + path("err") +
                                "\" | true; echo done >> \"" + path("err") + "\"";
    EXPECT_EQ(std::system(command.c_str()), 0);
    EXPECT_EQ(readWholeFile(path("err")), "jsteps: cannot write to standard output: Broken pipe\ndone\n");
}

// Pipes from some programs do not wait, but tell that they are full or still empty.
TEST_F(CommandLine, WaitsForPipesThatDoNotWait) {
    for (const bool writing : {true, false}) {
        int ends[2];
        ASSERT_EQ(::pipe(ends), 0);
        const int ours = ends[writing ? 0 : 1], theirs = ends[writing ? 1 : 0];
        ASSERT_EQ(::fcntl(theirs, F_SETFL, O_NONBLOCK), 0);
        const pid_t child = ::fork();
        if (child == 0) {
            ::dup2(theirs, writing ? 1 : 0);
            ::close(ours);
            writing ? ::execl(JSTEPS_PROGRAM, "jsteps", "-e", "for (let i = 0; i < 100000; i++) console.log('line');", nullptr)
                    : ::execl(JSTEPS_PROGRAM, "jsteps", "compile", "-", "-o", path("out").c_str(), nullptr);
            ::_exit(121);
        }
        ::close(theirs);
        ::usleep(200000);
        std::size_t total = 0;
        if (writing) {
            char block[4096];
            for (ssize_t count = 0; (count = ::read(ours, block, sizeof block)) > 0;) {
                total += static_cast<std::size_t>(count);
            }
            EXPECT_EQ(total, 500000u);
        } else {
            EXPECT_EQ(::write(ours, "a = 1;", 6), 6);
        }
        ::close(ours);
        int status = 0;
        EXPECT_EQ(::waitpid(child, &status, 0), child);
        EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << status;
    }
}

TEST_F(CommandLine, NoticesAFileThatMayNotGrow) {
    const std::string command = "ulimit -f 1; \"" JSTEPS_PROGRAM "\" -e 'for (;;) console.log(1)' > \"" + path("out") + "\" 2>\"" + path("err") + "\"";
    const int status = std::system(command.c_str());
    EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 2) << status;
    EXPECT_EQ(readWholeFile(path("err")), "jsteps: cannot write to standard output: File too large\n");
}

TEST_F(CommandLine, AppliesTheLimits) {
    EXPECT_EQ(jsteps({"--max-steps", "1000", "-e", "for (;;);"}).status, 4);
    for (const char* command : {"run", "interpret"}) {
        EXPECT_EQ(jsteps({command, "--max-steps", "1000", "-e", "console.log('before'); for (;;);"}),
                  (Outcome{4, "before\n", "jsteps: the script was stopped after 1000 steps\n"}));
    }
    const Outcome memory = jsteps({"--max-memory", "20M", "-e", "const a = []; for (;;) a.push([a.length]);"});
    EXPECT_EQ(memory, (Outcome{4, "", "jsteps: the script needs more than 20 MiB of memory\n"}));
    const std::string depth = "let n = 0; const f = () => { n++; f(); }; try { f(); } catch { console.log(n); }";
    EXPECT_EQ(jsteps({"--max-call-depth", "7", "-e", depth}).output, "7\n");
    writeWholeFile(path("large.js"), repeated("// a comment\n", 100000));
    EXPECT_EQ(jsteps({"--max-memory", "1M", "large.js"}),
              (Outcome{4, "", "jsteps: large.js is larger than the memory limit\n"}));
    EXPECT_EQ(jsteps({"--max-memory", "100M", "large.js"}).status, 0);
    // A program needs more memory than its text. Every command that reads one has the limit.
    writeWholeFile(path("dense.js"), repeated("a=1;", 100000));
    EXPECT_EQ(jsteps({"compile", "dense.js", "-o", "dense.jsa"}).status, 0);
    EXPECT_EQ(jsteps({"compile", "--binary", "dense.js", "-o", "dense.jsb"}).status, 0);
    for (const std::vector<std::string>& arguments : std::vector<std::vector<std::string>>{
             {"run", "dense.js"}, {"interpret", "dense.js"}, {"check", "dense.js"}, {"tokens", "dense.js"}, {"ast", "dense.js"},
             {"compile", "dense.js"}, {"assemble", "dense.jsa", "-o", "none"}, {"disasm", "dense.jsb"}, {"exec", "dense.jsb"}}) {
        // A bit more than the size of the file.
        const std::string limit = std::to_string(fs::file_size(path(arguments[1])) * 5 / 4);
        std::vector<std::string> limited = arguments;
        limited.insert(limited.begin() + 1, "--max-memory=" + limit);
        EXPECT_EQ(jsteps(limited), (Outcome{4, "", "jsteps: the program is too large, reading it needs more than " + limit + " bytes of memory\n"}))
            << arguments[0];
    }
    EXPECT_FALSE(fs::exists(path("none")));
    // Endless input ends at the limit as well.
    EXPECT_EQ(jsteps({"--max-memory", "10M", "/dev/zero"}).status, 4);
}

TEST_F(CommandLine, SeparatesTheStreams) {
    const Outcome outcome = jsteps({"--trace", "-e", "console.log(1); console.error('two');"});
    EXPECT_EQ(outcome.output, "1\n");
    EXPECT_NE(outcome.messages.find("\ntwo\n"), std::string::npos) << outcome;
    EXPECT_NE(outcome.messages.find("f0:0"), std::string::npos) << outcome;
    // With both in one file the order is kept.
    const std::string command = std::string("\"") + JSTEPS_PROGRAM + "\" -e 'console.log(1); console.error(2); console.log(3); null.x' > \"" +
                                path("both") + "\" 2>&1; true";
    EXPECT_EQ(std::system(command.c_str()), 0);
    EXPECT_EQ(readWholeFile(path("both")).substr(0, 8), "1\n2\n3\n<t");
}

TEST_F(CommandLine, ComparesTheEngines) {
    writeWholeFile(path("a.js"), "let n = 0; for (let i = 0; i < 1000; i++) n += i; console.log(n);");
    const Outcome outcome = jsteps({"bench", "--rounds", "3", "a.js"});
    EXPECT_EQ(outcome.status, 0) << outcome;
    EXPECT_NE(outcome.output.find("of 3 rounds"), std::string::npos) << outcome;
    EXPECT_NE(outcome.output.find("a.js"), std::string::npos) << outcome;
    EXPECT_NE(outcome.output.find("same\n"), std::string::npos) << outcome;
    // A result that depends on chance is noticed.
    writeWholeFile(path("b.js"), "console.log(Math.random());");
    const Outcome different = jsteps({"bench", "--rounds", "1", "b.js"});
    EXPECT_EQ(different.status, 1) << different;
    EXPECT_NE(different.output.find("DIFFERENT\n"), std::string::npos) << different;
    writeWholeFile(path("c.js"), "console.log(1); null.x;");
    const Outcome failing = jsteps({"bench", "--rounds", "1", "c.js", "a.js"});
    EXPECT_EQ(failing.status, 1) << failing;
    EXPECT_NE(failing.output.find("ends with an error\na.js"), std::string::npos) << failing;
    writeWholeFile(path("c.js"), "a b");
    EXPECT_EQ(jsteps({"bench", "c.js"}).status, 3);
    EXPECT_EQ(jsteps({"bench", "a.js", "none.js"}).status, 2);
}

// Runs all commands of the README in a copy of the examples and compares what
// they print. Those that measure time stand in blocks of another kind.
TEST_F(CommandLine, PrintsWhatTheReadmeShows) {
    fs::copy(JSTEPS_SOURCE "/examples", folder, fs::copy_options::recursive);
    std::istringstream page(readWholeFile(JSTEPS_SOURCE "/README.md"));
    std::vector<std::string> lines;  // of the blocks with commands
    bool inside = false;
    for (std::string line; std::getline(page, line);) {
        if (line.rfind("```", 0) == 0) {
            inside = line == "```console";
        } else if (inside) {
            lines.push_back(line);
        }
    }
    const auto startsWith = [&](std::size_t i, const char* text) { return i < lines.size() && lines[i].rfind(text, 0) == 0; };
    const std::string program = fs::path(JSTEPS_PROGRAM).parent_path().string();
    int commands = 0;
    for (std::size_t i = 0; i < lines.size(); ++commands) {
        ASSERT_TRUE(startsWith(i, "$ ")) << lines[i];
        std::string command = lines[i++].substr(2);
        for (; startsWith(i, "> "); ++i) {
            command += "\n" + lines[i].substr(2);
        }
        std::string wanted;
        for (; i < lines.size() && !startsWith(i, "$ "); ++i) {
            wanted += lines[i] + "\n";
        }
        writeWholeFile(path("command.sh"), "PATH='" + program + "':\"$PATH\"\n" + command + "\n");
        const std::string shell = "cd '" + folder.string() + "' && sh command.sh > printed.txt 2>&1";
        EXPECT_TRUE(WIFEXITED(std::system(shell.c_str())));
        EXPECT_EQ(readWholeFile(path("printed.txt")), wanted) << command;
    }
    EXPECT_GE(commands, 15);
}

// The first example of the README has to be the file that it speaks of.
TEST(Readme, ShowsTheFirstExample) {
    const std::string page = readWholeFile(JSTEPS_SOURCE "/README.md");
    EXPECT_NE(page.find("```js\n" + readWholeFile(JSTEPS_SOURCE "/examples/first.js") + "```"), std::string::npos);
}

}  // namespace
}  // namespace jsteps::testing
