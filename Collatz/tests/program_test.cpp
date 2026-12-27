#include <fcntl.h>
#include <gtest/gtest.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "process.hpp"

namespace {

using Arguments = std::vector<std::string>;

std::size_t line_count(const std::string& text) {
    return static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

// The program must refuse, say why on standard error, and leave standard output empty.
void expect_refused(const Arguments& arguments, const std::string& reason, int code = 2) {
    const Outcome outcome = run_program(arguments);
    std::string line;
    for (const std::string& argument : arguments) line += " '" + argument + "'";
    SCOPED_TRACE("hailstone" + line);
    EXPECT_EQ(outcome.code, code);
    EXPECT_EQ(outcome.out, "");
    EXPECT_TRUE(contains(outcome.err, reason)) << outcome.err;
}

std::string read_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

class Scratch {
public:
    explicit Scratch(const std::string& name) : path(testing::TempDir() + "hailstone_" + std::to_string(getpid()) + "_" + name) {}
    ~Scratch() { std::remove(path.c_str()); }
    const std::string path;
};

}  // namespace

TEST(Program, PrintsASequenceAndItsSummary) {
    const Outcome outcome = run_program({"seq", "6"});
    EXPECT_EQ(outcome.code, 0);
    EXPECT_EQ(outcome.err, "");
    EXPECT_EQ(outcome.out,
              "       0  6\n"
              "       1  3\n"
              "       2  10\n"
              "       3  5\n"
              "       4  16\n"
              "       5  8\n"
              "       6  4\n"
              "       7  2\n"
              "       8  1\n"
              "\n"
              "start          6\n"
              "status         complete\n"
              "steps          8\n"
              "odd steps      2\n"
              "even steps     6\n"
              "peak           16\n"
              "peak digits    2\n"
              "peak position  4\n"
              "stopping time  1\n");
    EXPECT_EQ(line_count(run_program({"seq", "27", "--format", "csv"}).out), 113U);  // header and 112 values
    EXPECT_EQ(run_program({"seq", "1", "--format=csv"}).out, "index,value\n0,1\n");
    EXPECT_TRUE(contains(run_program({"seq", "1"}).out, "stopping time  undefined\n"));
}

TEST(Program, ShortFormsAreTheSame) {
    EXPECT_EQ(run_program({"s", "27"}).out, run_program({"seq", "27"}).out);
    EXPECT_EQ(run_program({"g", "30", "--seed", "4"}).out, run_program({"random", "30", "--seed", "4"}).out);
    EXPECT_EQ(run_program({"s", "27"}).code, 0);
}

TEST(Program, FaultyNumbersAreRefused) {
    expect_refused({"s", "0"}, "must be at least 1");
    expect_refused({"s", "00"}, "must be at least 1");
    expect_refused({"s", ""}, "empty");
    expect_refused({"s", "-5"}, "'-5' is negative; the number must be positive");
    expect_refused({"s", "abc"}, "'abc' is not a number");
    expect_refused({"s", "1.5"}, "fraction");
    expect_refused({"s", "1e3"}, "exponent notation");
    expect_refused({"s", "2x"}, "unexpected 'x'");
    expect_refused({"s", "9^999999999"}, "more than 100000 decimal digits");
    expect_refused({"scan", "0", "5"}, "must be at least 1");
    expect_refused({"scan", "1", "-5"}, "must be positive");
    expect_refused({"scan", "7", "5"}, "the range is empty");
    expect_refused({"scan", "1", "2^63"}, "more than 2^63 - 1 numbers");
    EXPECT_EQ(run_program({"s", "+5"}).out, run_program({"s", "5"}).out);
    EXPECT_EQ(run_program({"s", "007"}).out, run_program({"s", "7"}).out);
    EXPECT_EQ(run_program({"seq", "1_0"}).out, run_program({"seq", "0xa"}).out);
}

TEST(Program, FaultyRandomRequestsAreRefused) {
    expect_refused({"g", "0"}, "from 1 to 100000");
    expect_refused({"g", "-1"}, "from 1 to 100000");
    expect_refused({"g", "abc"}, "from 1 to 100000");
    expect_refused({"g", "99999999999999"}, "from 1 to 100000");
    expect_refused({"g", "3x"}, "from 1 to 100000");
    expect_refused({"g", "11", "--max-digits", "10"}, "from 1 to 10");
    expect_refused({"g", "5", "--seed", "18446744073709551616"}, "--seed expects");
}

TEST(Program, RandomStartsHaveTheRequestedLength) {
    for (int run = 0; run < 25; ++run) {
        const Outcome outcome = run_program({"g", "5", "--format", "csv", "--summary"});
        ASSERT_EQ(outcome.code, 0);
        const std::string row = outcome.out.substr(outcome.out.find('\n') + 1);
        ASSERT_EQ(row.find(','), 5U) << row;
        ASSERT_NE(row[0], '0');
    }
    const Arguments request = {"g", "20", "--summary"};
    EXPECT_NE(run_program(request).out, run_program(request).out);
    EXPECT_TRUE(contains(run_program({"g", "3", "--seed", "12", "--summary"}).out, "seed           12\n"));
    EXPECT_TRUE(contains(run_program({"g", "3", "--seed", "12", "--format", "csv"}).err, "seed 12\n"));
}

TEST(Program, WrongUsage) {
    expect_refused({}, "missing command");
    expect_refused({"frob"}, "unknown command 'frob'");
    expect_refused({"seq"}, "seq needs a number");
    expect_refused({"seq", "5", "6"}, "unexpected argument '6'");
    expect_refused({"info"}, "info needs a number or --stdin");
    expect_refused({"scan", "1"}, "scan needs the first and the last number");
    expect_refused({"random"}, "random needs a number of digits");
    expect_refused({"seq", "5", "--frob"}, "unknown option '--frob'");
    expect_refused({"seq", "5", "--top", "3"}, "--top does not apply to seq");
    expect_refused({"scan", "1", "5", "--head", "3"}, "--head does not apply to scan");
    expect_refused({"seq", "5", "--format"}, "--format expects a value");
    expect_refused({"seq", "5", "--format", "xml"}, "text, csv, json, jsonl");
    expect_refused({"seq", "5", "--quiet=1"}, "--quiet takes no value");
    expect_refused({"seq", "5", "--head", "3x"}, "--head expects a whole number");
    expect_refused({"seq", "5", "--max-steps", "-1"}, "--max-steps expects a whole number");
    expect_refused({"seq", "5", "--max-steps", "9223372036854775808"}, "--max-steps expects a whole number");
    expect_refused({"scan", "1", "5", "--threads", "0"}, "--threads expects a whole number from 1 to 256");
    expect_refused({"scan", "1", "5", "--threads", "257"}, "--threads expects a whole number from 1 to 256");
    expect_refused({"scan", "1", "5", "--top", "10001"}, "--top expects a whole number from 1 to 10000");
    expect_refused({"scan", "1", "5", "--records", "none"}, "steps, peak, both");
    expect_refused({"scan", "1", "5", "--table-mib", "0"}, "--table-mib expects a whole number from 1 to 4096");
}

TEST(Program, HelpAndVersion) {
    const Outcome help = run_program({"--help"});
    EXPECT_EQ(help.code, 0);
    EXPECT_EQ(help.err, "");
    for (const char* option : {"--format", "--output", "--max-steps", "--max-digits", "--shortcut", "--summary", "--head",
                               "--tail", "--stdin", "--records", "--top", "--threads", "--progress", "--seed", "--quiet"})
        EXPECT_TRUE(contains(help.out, option)) << option;
    EXPECT_EQ(run_program({"scan", "--help"}).out, help.out);
    const Outcome version = run_program({"--version"});
    EXPECT_EQ(version.code, 0);
    EXPECT_EQ(version.out, "hailstone " PROGRAM_VERSION "\n");
}

TEST(Program, HeadAndTailMarkTheGap) {
    EXPECT_EQ(run_program({"seq", "27", "--head", "2", "--tail", "1", "--format", "csv"}).out,
              "index,value\n0,27\n1,82\n111,1\n");
    const std::string both = run_program({"seq", "27", "--head", "2", "--tail", "1"}).out;
    EXPECT_EQ(both.find("       0  27\n       1  82\n     ...  109 values omitted\n     111  1\n\nstart"), 0U) << both;
    EXPECT_EQ(run_program({"seq", "27", "--head", "2"}).out.find("       0  27\n       1  82\n     ...  110 values omitted\n\n"),
              0U);
    EXPECT_EQ(run_program({"seq", "27", "--tail", "2"}).out.find("     ...  110 values omitted\n     110  2\n     111  1\n\n"),
              0U);
    EXPECT_TRUE(contains(run_program({"seq", "27", "--tail", "2", "--format", "jsonl"}).out, "{\"omitted\":110}\n"));
    // No gap, no mark: 6 has 9 values.
    const std::string full = run_program({"seq", "6"}).out;
    EXPECT_EQ(run_program({"seq", "6", "--head", "9"}).out, full);
    EXPECT_EQ(run_program({"seq", "6", "--tail", "9"}).out, full);
    EXPECT_EQ(run_program({"seq", "6", "--head", "5", "--tail", "4"}).out, full);
    EXPECT_EQ(run_program({"seq", "6", "--head", "5", "--tail", "5"}).out, full);
    EXPECT_TRUE(contains(run_program({"seq", "6", "--head", "5", "--tail", "3"}).out, "1 value omitted"));
}

TEST(Program, JsonFormats) {
    EXPECT_EQ(run_program({"seq", "2", "--format", "json"}).out,
              "{\"values\":[\n{\"index\":0,\"value\":\"2\"},\n{\"index\":1,\"value\":\"1\"}],\n\"omitted\":0,\n\"summary\":{"
              "\"n\":\"2\",\"rule\":\"standard\",\"status\":\"complete\",\"steps\":1,\"odd_steps\":0,\"even_steps\":1,"
              "\"peak\":\"2\",\"peak_index\":0,\"stopping_time\":1}}\n");
    EXPECT_EQ(run_program({"info", "1", "--format", "jsonl"}).out,
              "{\"n\":\"1\",\"rule\":\"standard\",\"status\":\"complete\",\"steps\":0,\"odd_steps\":0,\"even_steps\":0,"
              "\"peak\":\"1\",\"peak_index\":0,\"stopping_time\":null}\n");
    EXPECT_EQ(run_program({"scan", "1", "3", "--format", "jsonl", "--records", "steps"}).out,
              "{\"kind\":\"steps\",\"n\":\"1\",\"steps\":0,\"peak\":\"1\"}\n"
              "{\"kind\":\"steps\",\"n\":\"2\",\"steps\":1,\"peak\":\"2\"}\n"
              "{\"kind\":\"steps\",\"n\":\"3\",\"steps\":7,\"peak\":\"16\"}\n"
              "{\"kind\":\"summary\",\"from\":\"1\",\"to\":\"3\",\"rule\":\"standard\",\"status\":\"complete\","
              "\"finished\":3,\"finished_to\":\"3\",\"records_compared_with\":\"all smaller starts\"}\n");
}

TEST(Program, InfoTreatsAllNumbersAndKeepsTheHighestCode) {
    const Outcome outcome = run_program({"info", "27", "abc", "6", "--format", "csv"});
    EXPECT_EQ(outcome.code, 2);
    EXPECT_EQ(outcome.out,
              "n,status,steps,odd_steps,even_steps,peak,peak_index,stopping_time\n"
              "27,complete,111,41,70,9232,77,96\n"
              "6,complete,8,2,6,16,4,1\n");
    EXPECT_TRUE(contains(outcome.err, "'abc' is not a number"));
    const Outcome limited = run_program({"info", "abc", "27", "6", "--max-steps", "8", "--format", "csv"});
    EXPECT_EQ(limited.code, 3);
    EXPECT_TRUE(contains(limited.out, "27,step_limit,8,4,4,142,8,\n6,complete,8,")) << limited.out;
    // A number that fits into no memory does not take the others with it either.
    const Outcome enormous = run_program({"info", "6", "2^99999999999999999", "1", "--max-digits", "0", "--format", "csv"});
    EXPECT_EQ(enormous.code, 2);
    EXPECT_EQ(line_count(enormous.out), 3U) << enormous.out;
    EXPECT_TRUE(contains(enormous.err, "'2^99999999999999999' is too large to be computed")) << enormous.err;
}

TEST(Program, ReadsNumbersFromStandardInput) {
    RunSetup setup;
    setup.input = "# numbers\n27\r\n\n   \n 6 # with a remark\nx1\n0x1b";
    const Outcome outcome = run_program({"info", "--stdin", "--format", "csv"}, setup);
    EXPECT_EQ(outcome.code, 2);
    EXPECT_EQ(line_count(outcome.out), 4U);  // header, 27, 6, 27
    EXPECT_TRUE(contains(outcome.err, "standard input, line 6: 'x1' is not a number")) << outcome.err;
    setup.input = "";
    EXPECT_EQ(run_program({"info", "--stdin", "--format", "json"}, setup).out, "{\"results\":[\n\n]}\n");
    setup.input_path = "/";  // opens, but cannot be read
    const Outcome unreadable = run_program({"info", "--stdin"}, setup);
    EXPECT_EQ(unreadable.code, 4);
    EXPECT_TRUE(contains(unreadable.err, "cannot read standard input"));
    // What is finished by then is kept, and the document is complete.
    const Outcome begun = run_program({"info", "1", "--stdin", "--format", "json"}, setup);
    EXPECT_EQ(begun.code, 4);
    EXPECT_EQ(begun.out, "{\"results\":[\n" + run_program({"info", "1", "--format", "json"}).out.substr(13));
    EXPECT_TRUE(contains(begun.err, "cannot read standard input"));
}

TEST(Program, InterruptedInfoEndsBetweenTwoNumbers) {
    // The input never ends, and no single sequence takes long enough to notice a request to stop.
    const Scratch fifo("numbers");
    ASSERT_EQ(mkfifo(fifo.path.c_str(), 0600), 0);
    std::thread writer([&] {
        sigset_t closed_pipe;
        sigemptyset(&closed_pipe);
        sigaddset(&closed_pipe, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &closed_pipe, nullptr);
        const int end = open(fifo.path.c_str(), O_WRONLY);
        std::string text = "x\n";
        while (write(end, text.data(), text.size()) > 0) text = "1\n2\n3\n# none\n\n";
        close(end);
    });
    RunSetup setup;
    setup.input_path = fifo.path;
    setup.output_path = "/dev/null";
    setup.interrupt_on = "line 1: 'x' is not a number";
    const Outcome outcome = run_program({"info", "--stdin", "--format", "csv"}, setup);
    writer.join();
    EXPECT_EQ(outcome.signal, 0);
    EXPECT_EQ(outcome.code, 3);
    EXPECT_TRUE(contains(outcome.err, "note: interrupted")) << outcome.err;
}

TEST(Program, StepLimitPrintsWhatWasFound) {
    const Outcome exact = run_program({"seq", "6", "--max-steps", "8"});
    EXPECT_EQ(exact.code, 0);
    const Outcome cut = run_program({"seq", "6", "--max-steps", "7", "--format", "csv"});
    EXPECT_EQ(cut.code, 3);
    EXPECT_EQ(cut.out, "index,value\n0,6\n1,3\n2,10\n3,5\n4,16\n5,8\n6,4\n7,2\n");
    EXPECT_TRUE(contains(cut.err, "1 was not reached within 7 steps (--max-steps)"));
    const Outcome quiet = run_program({"seq", "6", "--max-steps", "7", "--quiet"});
    EXPECT_EQ(quiet.code, 3);
    EXPECT_EQ(quiet.err, "");
    EXPECT_TRUE(contains(quiet.out, "status         step_limit\n"));
}

TEST(Program, DigitLimitPrintsWhatWasFound) {
    EXPECT_EQ(run_program({"info", "27", "--max-digits", "4"}).code, 0);  // the peak is 9232
    const Outcome cut = run_program({"info", "27", "--max-digits", "3"});
    EXPECT_EQ(cut.code, 3);
    EXPECT_TRUE(contains(cut.out, "status         digit_limit\n"));
    EXPECT_TRUE(contains(cut.err, "the next value has more than 3 digits (--max-digits)")) << cut.err;
    expect_refused({"seq", "1234", "--max-digits", "3"}, "more than 3 decimal digits");
}

TEST(Program, ScanAsTextAndCsv) {
    const Outcome text = run_program({"scan", "1", "30", "--top", "2"});
    EXPECT_EQ(text.code, 0);
    EXPECT_EQ(text.err, "");
    EXPECT_EQ(text.out,
              "scan 1 to 30, standard rule: complete\n"
              "\n"
              "steps records\n"
              "   n  steps  peak\n"
              "   1      0     1\n"
              "   2      1     2\n"
              "   3      7    16\n"
              "   6      8    16\n"
              "   7     16    52\n"
              "   9     19    52\n"
              "  18     20    52\n"
              "  25     23    88\n"
              "  27    111  9232\n"
              "\n"
              "peak records\n"
              "   n  steps  peak\n"
              "   1      0     1\n"
              "   2      1     2\n"
              "   3      7    16\n"
              "   7     16    52\n"
              "  15     17   160\n"
              "  27    111  9232\n"
              "\n"
              "most steps, 2 wanted\n"
              "   n  steps  peak\n"
              "  27    111  9232\n"
              "  25     23    88\n");
    const Outcome csv = run_program({"scan", "25", "30", "--top", "1", "--format", "csv"});
    EXPECT_EQ(csv.out,
              "kind,n,steps,peak\nsteps,25,23,88\nsteps,27,111,9232\npeak,25,23,88\npeak,27,111,9232\ntop,27,111,9232\n");
    EXPECT_TRUE(contains(csv.err, "does not begin at 1"));
    EXPECT_TRUE(contains(run_program({"scan", "25", "30"}).out, "does not begin at 1"));
    EXPECT_TRUE(contains(run_program({"scan", "25", "30", "--format", "json"}).out, "smaller starts of this range"));
}

TEST(Program, ScanResultDoesNotDependOnThreads) {
    const Arguments base = {"scan", "1", "400000", "--top", "50", "--format", "json", "--threads"};
    std::string first;
    for (const char* threads : {"1", "2", "4", "9"}) {
        Arguments arguments = base;
        arguments.emplace_back(threads);
        const Outcome outcome = run_program(arguments);
        EXPECT_EQ(outcome.code, 0);
        if (first.empty()) first = outcome.out;
        EXPECT_EQ(outcome.out, first) << threads;
    }
}

TEST(Program, ScanLimitNamesTheFinishedPart) {
    const Outcome outcome = run_program({"scan", "1", "1000", "--max-steps", "111"});
    EXPECT_EQ(outcome.code, 3);
    EXPECT_TRUE(contains(outcome.out, "finished part: 1 to 53\n")) << outcome.out;
    EXPECT_TRUE(contains(outcome.err, "start '54'")) << outcome.err;
    EXPECT_TRUE(contains(outcome.err, "the results cover 1 to 53")) << outcome.err;
}

TEST(Program, InterruptedScanReportsTheFinishedPart) {
    RunSetup setup;
    setup.interrupt_on = "progress:";
    const Outcome outcome = run_program({"scan", "1", "10^18", "--progress", "--threads", "2"}, setup);
    EXPECT_EQ(outcome.code, 3);
    EXPECT_EQ(outcome.signal, 0);
    const std::string head = "scan 1 to 1000000000000000000, standard rule: interrupted\nfinished part: 1 to ";
    ASSERT_EQ(outcome.out.find(head), 0U) << outcome.out;
    const std::size_t line_end = outcome.out.find('\n', head.size());
    const std::string last = outcome.out.substr(head.size(), line_end - head.size());
    EXPECT_TRUE(contains(outcome.err, "interrupted; the results cover 1 to " + last)) << outcome.err;
    // The tables are those of a complete scan of the finished part.
    const std::string part = run_program({"scan", "1", last}).out;
    EXPECT_EQ(outcome.out.substr(line_end + 1), part.substr(part.find('\n') + 1));
}

TEST(Program, ProgressGoesToStandardErrorOnRequest) {
    const Outcome outcome = run_program({"scan", "1", "100000", "--progress"});
    EXPECT_TRUE(contains(outcome.err, "progress: 100.0% (100000 of 100000)\n"));
    EXPECT_FALSE(contains(outcome.out, "progress"));
    EXPECT_EQ(run_program({"scan", "1", "100000"}).err, "");
}

TEST(Program, WritesToAFile) {
    const Scratch file("out.csv");
    const Outcome outcome = run_program({"seq", "6", "--format", "csv", "-o", file.path});
    EXPECT_EQ(outcome.code, 0);
    EXPECT_EQ(outcome.out, "");
    EXPECT_EQ(read_file(file.path), run_program({"seq", "6", "--format", "csv"}).out);
    // A wrong number leaves an existing file alone.
    const std::string before = read_file(file.path);
    EXPECT_EQ(run_program({"seq", "abc", "--output", file.path}).code, 2);
    EXPECT_EQ(run_program({"scan", "5", "1", "--output=" + file.path}).code, 2);
    EXPECT_EQ(read_file(file.path), before);
    const Outcome impossible = run_program({"seq", "6", "-o", testing::TempDir() + "no/such/directory/x"});
    EXPECT_EQ(impossible.code, 4);
    EXPECT_TRUE(contains(impossible.err, "cannot open"));
}

TEST(Program, ReportsOutputThatCannotBeWritten) {
    if (access("/dev/full", W_OK) != 0) GTEST_SKIP() << "/dev/full is not available";
    RunSetup full;
    full.output_path = "/dev/full";
    for (const Arguments& arguments : {Arguments{"seq", "27"}, Arguments{"info", "27"}, Arguments{"scan", "1", "9"},
                                       Arguments{"random", "3000"}, Arguments{"--help"}}) {
        const Outcome outcome = run_program(arguments, full);
        EXPECT_EQ(outcome.code, 4) << arguments[0];
        EXPECT_TRUE(contains(outcome.err, "cannot write to standard output")) << outcome.err;
    }
    EXPECT_EQ(run_program({"seq", "27", "-o", "/dev/full"}).code, 4);
    const Scratch file("limited");
    RunSetup limited;
    limited.largest_file = 4096;
    const Outcome cut = run_program({"seq", "2^2000-1", "-o", file.path}, limited);
    EXPECT_EQ(cut.code, 4) << "signal " << cut.signal;
    EXPECT_TRUE(contains(cut.err, "cannot write to")) << cut.err;
    RunSetup closed;
    closed.close_output = true;
    EXPECT_EQ(run_program({"seq", "27"}, closed).code, 4);
}

TEST(Program, MessagesNeverEndUpInTheOutputFile) {
    // With standard error closed, the output file must not take over its number.
    const Scratch file("out.csv");
    RunSetup setup;
    setup.close_errors = true;
    EXPECT_EQ(run_program({"info", "abc", "8", "--format", "csv", "-o", file.path}, setup).code, 2);
    EXPECT_EQ(read_file(file.path), "n,status,steps,odd_steps,even_steps,peak,peak_index,stopping_time\n8,complete,3,0,3,8,0,1\n");
}

TEST(Program, EndsQuietlyWhenTheReaderLeaves) {
    RunSetup setup;
    setup.read_lines = 3;
    const Outcome outcome = run_program({"random", "3000", "--seed", "1", "--format", "csv"}, setup);
    EXPECT_EQ(outcome.signal, 0);
    EXPECT_EQ(outcome.code, 0);
    EXPECT_EQ(outcome.err, "");
    EXPECT_EQ(line_count(outcome.out), 3U);
}
