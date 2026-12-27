#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>

#include "folder.hpp"
#include "process.hpp"

namespace {

namespace fs = std::filesystem;
using test::content;
using test::Folder;
using test::write;

Outcome nodewise(const std::vector<std::string>& arguments, const RunSetup& setup = {}) {
    return run_program(PROGRAM_PATH, arguments, setup);
}
Outcome solve(const std::string& netlist, std::vector<std::string> options = {}) {
    options.emplace_back("-");
    RunSetup setup;
    setup.input = netlist;
    return nodewise(options, setup);
}

const char* const divider = "V1 a 0 12\nR1 a m 2\nR2 m 0 4\n";

TEST(Program, OperatingPointAsText) {
    const Outcome outcome = solve(std::string(".title Voltage divider\n") + divider);
    EXPECT_EQ(outcome.code, 0);
    EXPECT_EQ(outcome.err, "");
    EXPECT_EQ(outcome.out,
              "Voltage divider\n"
              "\n"
              "operating point\n"
              "node         voltage\n"
              "a               12 V\n"
              "m                8 V\n"
              "\n"
              "part         voltage         current           power\n"
              "V1              12 V            -2 A           -24 W\n"
              "R1               4 V             2 A             8 W\n"
              "R2               8 V             2 A            16 W\n"
              "\n"
              "power: 24 W delivered, 24 W absorbed\n");
}

TEST(Program, OperatingPointAsCsvAndJson) {
    EXPECT_EQ(solve(divider, {"--format", "csv"}).out,
              "v(a),v(m),i(V1),p(V1),i(R1),p(R1),i(R2),p(R2)\n12,8,-2,-24,2,8,2,16\n");
    const Outcome json = solve("V1 a 0 12\nR1 a 0 5M\n", {"--format=json", "--precision=3"});
    EXPECT_EQ(json.code, 0);
    EXPECT_EQ(json.out,
              "{\n\"title\": \"\",\n"
              "\"warnings\": [\"line 2: '5M' means 0.005, because M stands for milli; mega is written meg\"],\n"
              "\"analyses\": [\n"
              "{\"type\": \"op\",\n"
              " \"columns\": [\"v(a)\", \"i(V1)\", \"p(V1)\", \"i(R1)\", \"p(R1)\"],\n"
              " \"units\": [\"V\", \"A\", \"W\", \"A\", \"W\"],\n"
              " \"rows\": [\n"
              "  [12, -2.4e+03, -2.88e+04, 2.4e+03, 2.88e+04]],\n"
              " \"parts\": [\n"
              "  {\"name\": \"V1\", \"voltage\": 12, \"current\": -2.4e+03, \"power\": -2.88e+04},\n"
              "  {\"name\": \"R1\", \"voltage\": 12, \"current\": 2.4e+03, \"power\": 2.88e+04}],\n"
              " \"power\": {\"delivered\": 2.88e+04, \"absorbed\": 2.88e+04}}\n"
              "]\n}\n");
}

TEST(Program, SmallCurrentsKeepDigitsAndSign) {
    const Outcome outcome = solve("V1 a 0 -1\nR1 a 0 7.5meg\n.print i(R1)\n");
    EXPECT_NE(outcome.out.find("-133.333 nA"), std::string::npos) << outcome.out;
}

const char* const all_analyses =
    ".title All\n.dc V1 0 1 0.5\n.ac lin 1 1k 1k\n.tran 1m 2m\n.op\n.print v(a) i(R1) p(R1) v(a,0)\n"
    "V1 a 0 1 ac 1\nR1 a 0 1k\n";

TEST(Program, AnalysesRunInTheOrderOfTheFile) {
    const Outcome outcome = solve(all_analyses, {"--format", "csv"});
    EXPECT_EQ(outcome.code, 0);
    EXPECT_EQ(outcome.out,
              "V1,v(a),i(R1),p(R1),\"v(a,0)\"\n0,0,0,0,0\n0.5,0.5,0.0005,0.00025,0.5\n1,1,0.001,0.001,1\n\n"
              "frequency,mag(v(a)),db(v(a)),phase(v(a)),mag(i(R1)),db(i(R1)),phase(i(R1)),\"mag(v(a,0))\",\"db(v(a,0))\",\"phase(v(a,0))\"\n"
              "1000,1,0,0,0.001,-60,0,1,0,0\n\n"
              "time,v(a),i(R1),p(R1),\"v(a,0)\"\n0,1,0.001,0.001,1\n0.001,1,0.001,0.001,1\n0.002,1,0.001,0.001,1\n\n"
              "v(a),i(R1),p(R1),\"v(a,0)\"\n1,0.001,0.001,1\n");
    EXPECT_EQ(outcome.err, "<stdin>: warning: p() is left out of the ac analysis, where it is not defined\n");
}

TEST(Program, OperatingPointInAddition) {
    const std::string netlist = std::string(divider) + ".dc V1 0 1 1\n.print v(m)\n";
    EXPECT_EQ(solve(netlist, {"--format", "csv"}).out, "V1,v(m)\n0,0\n1,0.666667\n");
    EXPECT_EQ(solve(netlist, {"--format", "csv", "--op"}).out, "v(m)\n8\n\nV1,v(m)\n0,0\n1,0.666667\n");
}

TEST(Program, SilentOutputsHaveNoDecibels) {
    const std::string netlist = "V1 a 0 5\nR1 a 0 1\nI1 0 b ac 1 180\nR2 b 0 1\n.ac lin 1 1 1\n";
    EXPECT_EQ(solve(netlist, {"--format", "csv"}).out,
              "frequency,mag(v(a)),db(v(a)),phase(v(a)),mag(v(b)),db(v(b)),phase(v(b))\n1,0,,0,1,0,180\n");
    const std::string json = solve(netlist, {"--format", "json"}).out;
    EXPECT_NE(json.find("[1, 0, null, 0, 1, 0, 180]"), std::string::npos) << json;
    const std::string text = solve(netlist).out;
    EXPECT_NE(text.find("           0 V               -           0 deg"), std::string::npos) << text;
}

TEST(Program, PhaseIsNeverMinus180) {
    // -179.9999999 degrees, shown with six digits.
    const Outcome outcome = solve("I1 0 b ac 1 -179.9999999\nR2 b 0 1\n.ac lin 1 1 1\n", {"--format", "csv"});
    EXPECT_NE(outcome.out.find("1,1,0,180\n"), std::string::npos) << outcome.out;
}

TEST(Program, Precision) {
    EXPECT_EQ(solve("V1 a 0 1\nR1 a 0 3\n.print i(R1)\n", {"--format", "csv", "--precision", "17"}).out, "i(R1)\n0.33333333333333331\n");
    EXPECT_EQ(solve("V1 a 0 1\nR1 a 0 3\n.print i(R1)\n", {"--format", "csv", "--precision", "3"}).out, "i(R1)\n0.333\n");
}

// ---- exit codes and messages -----------------------------------------------------------------------------------------

TEST(Program, ErrorsInTheNetlist) {
    const Folder folder;
    write(folder / "bad.net", "V1 a 0 1\n* note\nR1 a 0 -5\nR1 a 0 5M\n");
    const Outcome outcome = nodewise({folder / "bad.net"});
    EXPECT_EQ(outcome.code, 3);
    EXPECT_EQ(outcome.out, "");
    const std::string name = folder / "bad.net";
    EXPECT_EQ(outcome.err,
              name + ":3:8: error: resistance must be greater than 0, got -5\nR1 a 0 -5\n       ^\n" +
              name + ":4:8: warning: '5M' means 0.005, because M stands for milli; mega is written meg\nR1 a 0 5M\n       ^\n");
    EXPECT_EQ(nodewise({"--quiet", name}).err.find("warning"), std::string::npos);
    EXPECT_NE(nodewise({"--quiet", name}).err.find("error"), std::string::npos);
}

TEST(Program, ManyErrorsAreCounted) {
    std::string netlist;
    for (int i = 0; i < 21; ++i) netlist += "R" + std::to_string(i) + " a 0 0\n";
    const Outcome outcome = solve(netlist);
    EXPECT_NE(outcome.err.find("<stdin>:20:"), std::string::npos);
    EXPECT_EQ(outcome.err.find("<stdin>:21:"), std::string::npos);
    EXPECT_NE(outcome.err.find("<stdin>: error: 1 more error not shown\n"), std::string::npos) << outcome.err;
}

TEST(Program, CircuitsWithoutSolution) {
    const Outcome outcome = solve("V1 a 0 1\nV2 a 0 2\n");
    EXPECT_EQ(outcome.code, 1);
    EXPECT_EQ(outcome.err, "<stdin>: error: .op: 'V1' and 'V2' form a loop without resistance, in which the current is not determined\n");
    EXPECT_EQ(solve("").code, 1);
}

TEST(Program, AFailureInTheSecondAnalysisKeepsTheFirst) {
    const std::string netlist = ".options negr=1\nV1 a 0 1\nR1 a b 5\nR2 b 0 5\n.op\n.dc R2 -10 -5 5\n.print v(b)\n";
    const Outcome csv = solve(netlist, {"--format", "csv"});
    EXPECT_EQ(csv.code, 1);
    EXPECT_EQ(csv.out, "v(b)\n0.5\n\nR2,v(b)\n-10,2\n");
    const Outcome json = solve(netlist, {"--format", "json"});
    EXPECT_EQ(json.code, 1);
    EXPECT_NE(json.out.find("  [-10, 2]]}\n],\n\"error\": \".dc: the circuit has no unique solution for R2 = -5 ohm"), std::string::npos) << json.out;
    EXPECT_EQ(json.out.substr(json.out.size() - 4), "\"\n}\n");
}

TEST(Program, TooManyRows) {
    const Outcome outcome = solve("V1 a 0 1\nR1 a 0 1\n.dc V1 0 1 0.01\n", {"--max-rows", "100"});
    EXPECT_EQ(outcome.code, 3);
    EXPECT_NE(outcome.err.find("101 rows of output, the limit is 100"), std::string::npos) << outcome.err;
    EXPECT_EQ(solve("V1 a 0 1\nR1 a 0 1\n.dc V1 0 1 0.01\n", {"--max-rows", "101"}).code, 0);
}

TEST(Program, LimitsOfTheNetlist) {
    EXPECT_EQ(solve(divider, {"--max-nodes", "2"}).code, 3);
    EXPECT_EQ(solve(divider, {"--max-nodes", "3"}).code, 0);
    EXPECT_EQ(solve(divider, {"--max-parts", "2"}).code, 3);
    EXPECT_EQ(solve(divider, {"--max-line", "8"}).code, 3);
}

TEST(Program, WrongUsage) {
    const std::vector<std::vector<std::string>> cases = {
        {},          {"a", "b"},       {"--nonsense", "a"}, {"--format", "xml", "a"},   {"--precision", "2", "a"}, {"--precision", "18", "a"},
        {"-o"},      {"--op=1", "a"},  {"-x", "a"},         {"--max-rows", "-1", "a"},  {"--max-rows", "1e3", "a"}, {"--max-nodes", "0", "a"},
        {"a", "-o", ""}, {""},         {"--format"},        {"--precision", "", "a"},   {"--max-parts=99999999999999999999", "a"}};
    for (const std::vector<std::string>& arguments : cases) {
        const Outcome outcome = nodewise(arguments);
        EXPECT_EQ(outcome.code, 2) << outcome.err;
        EXPECT_EQ(outcome.out, "");
        EXPECT_EQ(outcome.err.substr(0, 17), "nodewise: error: ");
        EXPECT_NE(outcome.err.find("Try 'nodewise --help'."), std::string::npos);
    }
}

TEST(Program, HelpAndVersion) {
    const Outcome help = nodewise({"--help"});
    EXPECT_EQ(help.code, 0);
    EXPECT_EQ(help.err, "");
    for (const char* option : {"--check", "--op", "--format", "--output", "--precision", "--max-nodes", "--max-parts", "--max-line",
                               "--max-rows", "--quiet", "--help", "--version"})
        EXPECT_NE(help.out.find(option), std::string::npos) << option;
    EXPECT_EQ(nodewise({"--version"}).out, "nodewise " PROGRAM_VERSION "\n");
}

TEST(Program, OnlyChecking) {
    const Outcome good = solve(divider, {"--check"});
    EXPECT_EQ(good.code, 0);
    EXPECT_EQ(good.out, "<stdin>: no errors, 3 parts, 3 nodes\n");
    EXPECT_EQ(solve("V1 a 0 1\nV2 a 0 1\n", {"--check"}).code, 1);
    EXPECT_EQ(solve("V1 a 0 x\n", {"--check"}).code, 3);
    // The structure is judged for the analyses that the file asks for.
    EXPECT_EQ(solve("I1 0 a 1\nC1 a 0 1\n.tran 1 2 uic\n", {"--check"}).code, 0);
    EXPECT_EQ(solve("I1 0 a 1\nC1 a 0 1\n.tran 1 2 uic\n", {"--check", "--op"}).code, 1);
}

// ---- files -----------------------------------------------------------------------------------------------------------

TEST(Program, FilesThatCannotBeRead) {
    const Folder folder;
    const Outcome missing = nodewise({folder / "missing.net"});
    EXPECT_EQ(missing.code, 4);
    EXPECT_NE(missing.err.find("No such file"), std::string::npos);
    EXPECT_EQ(nodewise({folder / ""}).code, 4) << "a directory";
    const std::string dashed = folder / "-odd";
    write(dashed, divider);
    EXPECT_EQ(nodewise({"--check", "--", dashed}).code, 0);
}

TEST(Program, ResultsGoToAFile) {
    const Folder folder;
    write(folder / "in.net", divider);
    const Outcome outcome = nodewise({"-o", folder / "out.csv", "--format", "csv", folder / "in.net"});
    EXPECT_EQ(outcome.code, 0);
    EXPECT_EQ(outcome.out, "");
    EXPECT_EQ(content(folder / "out.csv").substr(0, 9), "v(a),v(m)");
    EXPECT_EQ(folder.files(), 2U);
    // As long as names can be; nothing may be appended to it for the temporary file.
    const std::string longest = folder / std::string(255, 'x');
    const Outcome second = nodewise({"-o", longest, folder / "in.net"});
    EXPECT_EQ(second.code, 0) << second.err;
    EXPECT_EQ(content(longest).substr(0, 9), "operating");
}

TEST(Program, AFailedRunLeavesTheOldFileAlone) {
    const Folder folder;
    write(folder / "out.txt", "precious");
    for (const char* netlist : {"V1 a 0 1\nV2 a 0 2\n", "R1 a 0 0\n", ".options negr=1\nV1 a 0 1\nR1 a b 5\nR2 b 0 5\n.op\n.dc R2 -10 -5 5\n"}) {
        EXPECT_NE(solve(netlist, {"--output=" + (folder / "out.txt")}).code, 0);
        EXPECT_EQ(content(folder / "out.txt"), "precious");
        EXPECT_NE(solve(netlist, {"-o", folder / "new.txt"}).code, 0);
        EXPECT_EQ(folder.files(), 1U);
    }
    EXPECT_EQ(solve(divider, {"-o", folder / "missing/out.txt"}).code, 4);
}

TEST(Program, ReplacingAFileKeepsLinkAndPermissions) {
    const Folder folder;
    write(folder / "real.txt", "old");
    chmod((folder / "real.txt").c_str(), 0640);
    fs::create_symlink("real.txt", folder / "link.txt");
    EXPECT_EQ(solve(divider, {"-o", folder / "link.txt"}).code, 0);
    EXPECT_TRUE(fs::is_symlink(folder / "link.txt"));
    EXPECT_EQ(content(folder / "real.txt").substr(0, 9), "operating");
    struct stat info = {};
    ASSERT_EQ(stat((folder / "real.txt").c_str(), &info), 0);
    EXPECT_EQ(info.st_mode & 0777, 0640U);
    EXPECT_EQ(folder.files(), 2U);
}

TEST(Program, ALinkToNothingLeadsToTheNewFile) {
    const Folder folder;
    fs::create_directory(folder / "below");
    fs::create_symlink("below/second", folder / "first");
    fs::create_symlink("new.txt", folder / "below/second");
    EXPECT_EQ(solve(divider, {"-o", folder / "first"}).code, 0);
    EXPECT_TRUE(fs::is_symlink(folder / "first"));
    EXPECT_EQ(content(folder / "below/new.txt").substr(0, 9), "operating");
    fs::create_symlink("circle", folder / "circle");
    const Outcome circle = solve(divider, {"-o", folder / "circle"});
    EXPECT_EQ(circle.code, 4) << circle.err;
    EXPECT_TRUE(fs::is_symlink(folder / "circle"));
}

TEST(Program, AnInterruptedRunLeavesNoFile) {
    const Folder folder;
    write(folder / "out.txt", "precious");
    RunSetup setup;
    setup.input = "V1 a 0 sin(0 1 1k)\nR1 a b 1\nC1 b 0 1u\n.tran 1u 9\n";
    setup.interrupt_when = [&] { return folder.files() == 2; };
    const Outcome outcome = nodewise({"-o", folder / "out.txt", "-"}, setup);
    EXPECT_EQ(outcome.signal, SIGINT);
    EXPECT_EQ(folder.files(), 1U);
    EXPECT_EQ(content(folder / "out.txt"), "precious");
}

const char* const long_run = "V1 a 0 sin(0 1 1k)\nR1 a 0 1\n.tran 1u 0.2\n";

TEST(Program, AFullDiskIsAnError) {
    if (access("/dev/full", W_OK) != 0) GTEST_SKIP() << "/dev/full is not available";
    for (const char* netlist : {divider, long_run}) {
        RunSetup setup;
        setup.input = netlist;
        setup.output_path = "/dev/full";
        const Outcome outcome = nodewise({"-"}, setup);
        EXPECT_EQ(outcome.code, 4);
        EXPECT_NE(outcome.err.find("cannot write to standard output: No space left"), std::string::npos) << outcome.err;
        EXPECT_EQ(solve(netlist, {"-o", "/dev/full"}).code, 4);
    }
    RunSetup setup;
    setup.output_path = "/dev/full";
    EXPECT_EQ(nodewise({"--help"}, setup).code, 4);
}

TEST(Program, ALimitOfTheFileSizeIsAnError) {
    const Folder folder;
    RunSetup setup;
    setup.input = long_run;
    setup.largest_file = 4096;
    const Outcome outcome = nodewise({"-o", folder / "out.txt", "-"}, setup);
    EXPECT_EQ(outcome.code, 4) << "signal " << outcome.signal;
    EXPECT_NE(outcome.err.find("cannot write to"), std::string::npos) << outcome.err;
    EXPECT_EQ(folder.files(), 0U) << "the unfinished file is gone";
}

TEST(Program, AClosedOutputIsAnError) {
    RunSetup closed;
    closed.input = divider;
    closed.close_output = true;
    EXPECT_EQ(nodewise({"-"}, closed).code, 4);
    RunSetup pipe;
    pipe.input = long_run;
    pipe.read_lines = 3;
    const Outcome outcome = nodewise({"-"}, pipe);
    EXPECT_EQ(outcome.code, 4);
    EXPECT_EQ(outcome.signal, 0);
    EXPECT_NE(outcome.err.find("Broken pipe"), std::string::npos) << outcome.err;
}

TEST(Program, ExamplesRun) {
    for (const auto& entry : fs::directory_iterator(EXAMPLES)) {
        for (const char* format : {"text", "csv", "json"}) {
            const Outcome outcome = nodewise({"--format", format, entry.path().string()});
            EXPECT_EQ(outcome.code, 0) << entry.path() << outcome.err;
            EXPECT_EQ(outcome.err, "") << entry.path();
            EXPECT_EQ(outcome.out.find("nan"), std::string::npos);
        }
    }
}

}  // namespace
