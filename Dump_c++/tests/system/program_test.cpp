// The program as a user sees it: arguments, files of every kind, the two output streams and the exit status.
#include <gtest/gtest.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <fstream>
#include <thread>

#include "json_reader.h"
#include "process.h"
#include "samples.h"
#include "tables.h"

namespace abidump::test {
namespace {

std::string library() { return sample_path("fleet", "gcc", "shared").empty() ? sample_path("fleet", "clang", "shared") : sample_path("fleet", "gcc", "shared"); }

/// Tests with a real library as input.
class Program : public testing::Test {
protected:
    void SetUp() override {
        file = library();
        if (file.empty()) GTEST_SKIP() << "there is no compiler for the samples";
    }
    std::string contents() const {
        const std::vector<unsigned char> bytes = read_file(file);
        return {bytes.begin(), bytes.end()};
    }
    std::string file;
    TemporaryFolder folder;
};

void expect_message(const RunResult& result, int status, const std::string& message) {
    EXPECT_EQ(result.status, status) << result.err;
    EXPECT_EQ(result.signal, 0);
    EXPECT_EQ(result.out, "");
    EXPECT_EQ(result.err.rfind("abidump: ", 0), 0u) << result.err;
    EXPECT_NE(result.err.find(message), std::string::npos) << result.err;
}

TEST_F(Program, HelpAndVersion) {
    for (const std::vector<std::string>& arguments : {std::vector<std::string>{"help"}, {"--help"}, {"-h"}, {file, "symbols", "--help"}}) {
        const RunResult result = run_program(arguments);
        EXPECT_EQ(result.status, 0);
        EXPECT_EQ(result.err, "");
        EXPECT_NE(result.out.find("abidump FILE vtables"), std::string::npos);
        for (const std::string& line : split_lines(result.out)) EXPECT_LE(line.size(), 110u) << line;
    }
    EXPECT_EQ(run_program({"--version"}).out, "abidump 1.0.0\n");
}

TEST_F(Program, WrongUse) {
    const std::vector<std::pair<std::vector<std::string>, std::string>> cases = {
        {{}, "the name of a file is missing"},
        {{file}, "the subcommand is missing"},
        {{file, "tables"}, "'tables'"},
        {{file, "vtables", "Car", "Radio"}, "'Radio'"},
        {{file, "vtables", "--id"}, "'--id'"},
        {{file, "vtables", "[abc"}, "the filter is not a valid regular expression"},
        {{file, "vtables", "*"}, "the filter is not a valid regular expression"},
        {{file, "diff"}, "diff needs the name of the new file"},
    };
    for (const auto& [arguments, message] : cases) {
        const RunResult result = run_program(arguments);
        expect_message(result, 2, message);
        EXPECT_EQ(split_lines(result.err).size(), 2u) << result.err;
        EXPECT_NE(result.err.find("Try 'abidump --help'."), std::string::npos);
    }
    EXPECT_EQ(run_program({file, "vtables", "[abc", "-F"}).status, 1) << "plain text cannot be wrong";
}

TEST_F(Program, ResultsAndMessagesUseDifferentStreams) {
    const std::string stripped = sample_path("fleet", "gcc", "stripped");
    if (stripped.empty()) GTEST_SKIP() << why_missing("fleet", "gcc", "stripped");
    const RunResult result = run_program({stripped, "symbols", "Car"});
    EXPECT_EQ(result.status, 0);
    EXPECT_EQ(result.out.find("abidump:"), std::string::npos);
    EXPECT_EQ(result.err.rfind("abidump: " + stripped + ": ", 0), 0u) << result.err;
    const RunResult nothing = run_program({file, "symbols", "Bicycle"});
    expect_message(nothing, 1, "no symbol matches the filter");
}

TEST_F(Program, FiltersAndOptionsInAnyOrder) {
    const std::string expected = run_program({file, "vtables", "Car", "--ids"}).out;
    EXPECT_NE(expected, "");
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{file, "vtables", "--ids", "Car"}, {"--ids", file, "vtables", "Car"}, {file, "vtables", "--ids", "--", "Car"},
          {file, "vtables", "--ids", "^C[a-c]r$"}, {file, "vtables", "--ids", "Car|Bicycle"}, {file, "vtables", "--ids", "cAR", "-i"},
          {file, "vtables", "--ids", "Car", "-F"}}) {
        EXPECT_EQ(run_program(arguments).out, expected);
    }
    EXPECT_EQ(run_program({file, "vtables", "cAR"}).status, 1);
    EXPECT_EQ(run_program({file, "vtables", "C.r", "-F"}).status, 1);
    EXPECT_NE(run_program({file, "symbols", "open(int, bool)", "-F"}).out, "");
    // Longer than any buffer somebody could have thought of.
    const std::string long_filter = std::string(100000, 'x') + "|^Car$";
    EXPECT_EQ(run_program({file, "vtables", "--ids", long_filter}).out, expected);
}

TEST_F(Program, StandardInput) {
    const std::string expected = run_program({file, "vtables", "--ids"}).out;
    RunOptions options;
    options.input = contents();
    EXPECT_EQ(run_program({"-", "vtables", "--ids"}, options).out, expected);
    options.input = "short";
    expect_message(run_program({"-", "vtables"}, options), 3, "standard input: ");
    options.input.clear();
    expect_message(run_program({"-", "vtables"}, options), 3, "standard input: ");
    options.input = contents();
    const RunResult same = run_program({file, "diff", "-"}, options);
    EXPECT_EQ(same.status, 0) << same.err;
    EXPECT_EQ(run_program({"-", "diff", file}, options).status, 0);
}

TEST_F(Program, NamedPipe) {
    const std::string pipe = folder.path("pipe");
    ASSERT_EQ(mkfifo(pipe.c_str(), 0600), 0);
    std::thread writer([&] {
        std::ofstream out(pipe, std::ios::binary);
        const std::string text = contents();
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
    });
    const RunResult result = run_program({pipe, "vtables", "--ids"});
    writer.join();
    EXPECT_EQ(result.status, 0) << result.err;
    EXPECT_EQ(result.out, run_program({file, "vtables", "--ids"}).out);
}

TEST_F(Program, FilesThatCannotBeRead) {
    expect_message(run_program({folder.path("missing.so"), "symbols"}), 2, "missing.so: cannot be opened: No such file");
    expect_message(run_program({folder.path(""), "symbols"}), 2, "directory");
    expect_message(run_program({"", "symbols"}), 2, "");
    if (geteuid() != 0) {
        const std::string secret = folder.write("secret", contents());
        ASSERT_EQ(chmod(secret.c_str(), 0), 0);
        expect_message(run_program({secret, "symbols"}), 2, "Permission denied");
    }
    expect_message(run_program({file, "diff", folder.path("missing.so")}), 2, "missing.so");
}

TEST_F(Program, FilesOfOtherKinds) {
    expect_message(run_program({folder.write("empty", std::string()), "symbols"}), 3, "empty: the file is empty");
    expect_message(run_program({folder.write("text", std::string(1000, 'a')), "vtables"}), 3, "not an ELF file");
    expect_message(run_program({folder.write("windows.exe", "MZ" + std::string(200, '\0')), "classes"}), 3, "not an ELF file");
    expect_message(run_program({folder.write("script", std::string("#!/bin/sh\n")), "classes"}), 3, "not an ELF file");
    expect_message(run_program({folder.write("half", contents().substr(0, contents().size() / 2)), "symbols"}), 3, "but the file has only");
    expect_message(run_program({file, "diff", folder.write("other", std::string("text"))}), 3, "other: ");
}

TEST_F(Program, HugeFileOfAnotherKind) {
    const std::string huge = folder.write("huge", std::string("text"));
    if (truncate(huge.c_str(), off_t{1} << 42) != 0) GTEST_SKIP() << "the file system has no files with gaps";
    const RunResult result = run_program({huge, "symbols"});
    expect_message(result, 3, "not an ELF file");
    EXPECT_LT(result.seconds, 5);
}

TEST_F(Program, EndlessInput) {
    // /dev/zero is no ELF file; the first bytes tell that. An ELF file without an end is stopped by the limit for memory.
    const RunResult zeros = run_program({"/dev/zero", "symbols"});
    expect_message(zeros, 3, "/dev/zero: ");
    EXPECT_LT(zeros.seconds, 5);
    if (with_sanitizer()) return;  // it reserves so much address space that a limit is not possible
    const RunResult endless = run_command({"sh", "-c", "ulimit -v 400000; { head -c 64 \"$1\"; cat /dev/zero; } | \"$2\" - symbols", "sh", file, program_path()});
    EXPECT_EQ(endless.status, 2) << endless.err;
    EXPECT_NE(endless.err.find("not enough memory"), std::string::npos) << endless.err;
}

TEST_F(Program, OutputThatCannotBeWritten) {
    if (access("/dev/full", W_OK) == 0) {
        for (const char* command : {"symbols", "vtables", "classes", "--help"}) {
            RunOptions options;
            options.out_file = "/dev/full";
            const RunResult result = run_program({file, command}, options);
            EXPECT_EQ(result.status, 2) << command;
            EXPECT_NE(result.err.find("the output cannot be written: No space left on device"), std::string::npos) << result.err;
        }
        RunOptions options;
        options.out_file = "/dev/full";
        EXPECT_EQ(run_program({file, "symbols", "--json"}, options).status, 2);
        EXPECT_EQ(run_program({file, "symbols", "Bicycle"}, options).status, 1) << "nothing had to be written";
    }
    RunOptions options;
    options.no_output = true;
    EXPECT_EQ(run_program({file, "symbols"}, options).status, 2);
}

TEST_F(Program, ReaderThatHasSeenEnough) {
    RunOptions options;
    options.closed_output = true;
    const RunResult result = run_program({file, "symbols"}, options);
    EXPECT_EQ(result.signal, 0);
    EXPECT_EQ(result.err, "");
    const RunResult head = run_command({"sh", "-c", "\"$1\" \"$2\" symbols | head -n 1", "sh", program_path(), file});
    EXPECT_EQ(split_lines(head.out).size(), 1u);
    EXPECT_EQ(head.err, "");
}

TEST_F(Program, ExitStatusOfEveryKind) {
    EXPECT_EQ(run_program({file, "vtables", "Car"}).status, 0);
    EXPECT_EQ(run_program({file, "vtables", "Bicycle"}).status, 1);
    EXPECT_EQ(run_program({file, "vtables", "("}).status, 2);
    EXPECT_EQ(run_program({folder.write("text", std::string("text")), "vtables"}).status, 3);
    EXPECT_EQ(run_program({file, "diff", file}).status, 0);
}

TEST_F(Program, FileNamesCannotSendCommandsToTheTerminal) {
    const RunResult result = run_program({"no\x1b[2Jfile\n", "symbols"});
    EXPECT_EQ(result.status, 2);
    EXPECT_EQ(result.err.find('\x1b'), std::string::npos);
    EXPECT_NE(result.err.find("no\\x1b[2Jfile\\x0a"), std::string::npos) << result.err;
    EXPECT_EQ(split_lines(result.err).size(), 1u);
}

TEST_F(Program, JsonIsOneDocumentWithTheSameContent) {
    for (const std::vector<std::string>& arguments :
         {std::vector<std::string>{file, "symbols", "--json"}, {file, "vtables", "--json"}, {file, "vtables", "--json", "--all", "--undefined", "--aliases"},
          {file, "classes", "--json"}, {file, "classes", "--json", "--tree"}, {file, "diff", file, "--json"}, {file, "symbols", "Bicycle", "--json"}}) {
        const RunResult result = run_program(arguments);
        const Json document = Json::parse(result.out);
        EXPECT_EQ(document["program"].text, "abidump");
        EXPECT_EQ(document["version"].text, "1.0.0");
        EXPECT_EQ(document["command"].text, arguments[1]);
        EXPECT_EQ(result.status, run_program({arguments[0], arguments[1], arguments[1] == "diff" ? file : "."}).status == 0 && arguments[2] != "Bicycle" ? 0 : 1);
    }
    std::string rows;
    const Json document = Json::parse(run_program({file, "vtables", "--json"}).out);
    for (const Json& table : document["files"][0]["vtables"].items) {
        for (const Json& part : table["parts"].items) {
            for (const Json& row : part["rows"].items) {
                if (row["kind"].text == "function") rows += row["name"].text + "\n";
            }
        }
    }
    std::string lines;
    for (std::string line : split_lines(run_program({file, "vtables"}).out)) {
        if (line.rfind("    ", 0) != 0 || line[4] == '(') continue;
        for (const char* mark : {" [complete]", " [deleting]", " (other library)"}) {
            const std::size_t place = line.find(mark);
            if (place != std::string::npos) line.erase(place);
        }
        lines += line.substr(4) + "\n";
    }
    EXPECT_EQ(rows, lines);
    const Json symbols = Json::parse(run_program({file, "symbols", "--json", "^Car::open"}).out);
    ASSERT_EQ(symbols["files"][0]["symbols"].items.size(), 1u);
    EXPECT_EQ(symbols["files"][0]["symbols"][0]["mangled"].text, "_ZN3Car4openEib");
}

TEST_F(Program, FileWithoutADescriptionStillGivesADocument) {
    const RunResult result = run_program({folder.write("text", std::string("text")), "symbols", "--json"});
    EXPECT_EQ(result.status, 3);
    EXPECT_NE(result.err.find("not an ELF file"), std::string::npos);
}

TEST_F(Program, MangledNames) {
    const RunResult result = run_program({file, "vtables", "Car", "--ids", "--no-demangle"});
    EXPECT_NE(result.out.find("VTable for _ZTV3Car:\n    [0] _ZN3CarD1Ev"), std::string::npos) << result.out;
    EXPECT_NE(run_program({file, "symbols", "--show-mangled", "^Car::open"}).out.find("    _ZN3Car4openEib    Car::open(int, bool)\n"), std::string::npos);
    EXPECT_NE(run_program({file, "classes", "--no-demangle", "Car"}).out.find("_ZTI3Car : _ZTI7Vehicle (offset 0), _ZTI5Radio (offset 16)\n"), std::string::npos)
        << run_program({file, "classes", "--no-demangle", "Car"}).out;
}

TEST_F(Program, WorksWithoutAnyEnvironment) {
    const RunResult result = run_command({"env", "-i", program_path(), file, "vtables", "Car", "--ids"});
    EXPECT_EQ(result.out, run_program({file, "vtables", "Car", "--ids"}).out);
}

TEST_F(Program, StandardInputAndErrorCanBeClosed) {
    const RunResult result = run_command({"sh", "-c", "\"$1\" \"$2\" vtables Car --ids <&- 2>&-", "sh", program_path(), file});
    EXPECT_EQ(result.status, 0);
    EXPECT_EQ(result.out, run_program({file, "vtables", "Car", "--ids"}).out);
}

}  // namespace
}  // namespace abidump::test
