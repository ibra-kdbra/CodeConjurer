// The commands, called as functions: options, exit statuses, messages and files.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>

#include <gtest/gtest.h>

#include "formats/banks.hpp"
#include "model/demo.hpp"
#include "raw_bank.hpp"
#include "tools/command_line.hpp"
#include "tools/tools.hpp"

namespace fs = std::filesystem;

namespace {

struct Result {
    int status = -1;
    std::string out, err;
};

Result run(const std::string& tool, const std::vector<std::string>& arguments, const std::string& input = "") {
    std::istringstream in(input);
    std::ostringstream out, err;
    Result result;
    result.status = fm::runTool(tool, arguments, {in, out, err});
    result.out = out.str();
    result.err = err.str();
    return result;
}

std::string readFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void writeFile(const fs::path& path, const std::string& data) { std::ofstream(path, std::ios::binary) << data; }

const std::vector<std::string> kBankTools = {"bnk2mml", "bnk2opl", "bnk2sbi", "ibk2mml", "ibk2opl", "ibk2sbi"};

class Tools : public ::testing::Test {
protected:
    void SetUp() override {
        const auto* test = ::testing::UnitTest::GetInstance()->current_test_info();
        directory = fs::temp_directory_path() / ("fmpatches-" + std::string(test->name()) + "-" + std::to_string(std::random_device()()));
        fs::create_directories(directory);
        writeFile(directory / "demo.bnk", fm::writeBnk(fm::demoBank()));
        writeFile(directory / "demo.ibk", fm::writeIbk(fm::demoBank()));
        writeFile(directory / "demo.bin", fm::demoPc98());
        writeFile(directory / "demo.csv", fm::demoTable());
    }
    void TearDown() override { fs::remove_all(directory); }

    std::string path(const std::string& name) const { return (directory / name).string(); }
    std::string content(const std::string& name) const { return readFile(directory / name); }
    std::vector<std::string> names() const {
        std::vector<std::string> result;
        for (const auto& entry : fs::directory_iterator(directory)) result.push_back(entry.path().filename().string());
        std::sort(result.begin(), result.end());
        return result;
    }
    std::string bank(const std::string& tool) const { return path(tool.substr(0, 3) == "ibk" ? "demo.ibk" : "demo.bnk"); }
    // A bank in which record i has the level i % 64
    void writeNumbered(const std::string& name, std::size_t count) const {
        std::vector<raw::Record> records(count);
        for (std::size_t i = 0; i < count; ++i) records[i].at(0, raw::Level) = static_cast<raw::Byte>(i % 64);
        writeFile(directory / name, raw::plainFile(records).bytes());
    }

    fs::path directory;
};

std::size_t count(const std::string& text, const std::string& part) {
    std::size_t result = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) ++result;
    return result;
}

} // namespace

TEST(CommandLine, Options) {
    const std::vector<fm::Option> options = {{"name", 'n', "TEXT", ""}, {"flag", 'f', "", ""}, {"other", 'o', "", ""}, {"header", 0, "", ""}};
    const fm::CommandLine line(options, {"a", "-n", "x", "-fo", "--", "-b", "--flag"});
    EXPECT_EQ(line.value("name"), "x");
    EXPECT_TRUE(line.has("flag") && line.has("other"));
    EXPECT_EQ(line.operands(), (std::vector<std::string>{"a", "-b", "--flag"}));
    EXPECT_EQ(fm::CommandLine(options, {"--name=a=b"}).value("name"), "a=b");
    EXPECT_EQ(fm::CommandLine(options, {"--name", "-f"}).value("name"), "-f");
    EXPECT_EQ(fm::CommandLine(options, {"--name="}).value("name", "z"), "");
    EXPECT_EQ(fm::CommandLine(options, {"-fnx"}).value("name"), "x");
    EXPECT_EQ(fm::CommandLine(options, {"-"}).operands(), std::vector<std::string>{"-"});
    EXPECT_TRUE(fm::CommandLine(options, {"-header"}).has("header"));
    for (const std::vector<std::string>& wrong :
         {std::vector<std::string>{"--nam"}, {"--name"}, {"-n"}, {"-x"}, {"-fx"}, {"--flag=1"}, {"-n", "a", "-n", "b"}, {"---flag"}, {"-headers"}})
        EXPECT_THROW(fm::CommandLine(options, wrong), fm::UsageError) << wrong[0];
}

TEST(CommandLine, Numbers) {
    EXPECT_EQ(fm::parseNumber("0", "x", 0, 9), 0u);
    EXPECT_EQ(fm::parseNumber("009", "x", 0, 9), 9u);
    EXPECT_EQ(fm::parseNumber("0x1fF", "x", 0, 511, true), 511u);
    EXPECT_EQ(fm::parseNumber("18446744073709551615", "x", 0, ~0ull), ~0ull);
    for (const char* wrong : {"", "10", "1x", "3.5", "+4", "-1", " 1", "1 ", "0x1", "99999999999999999999999", "one"})
        EXPECT_THROW(fm::parseNumber(wrong, "x", 0, 9), fm::UsageError) << wrong;
    EXPECT_THROW(fm::parseNumber("18446744073709551616", "x", 0, ~0ull), fm::UsageError);
    EXPECT_THROW(fm::parseNumber("0x", "x", 0, 9, true), fm::UsageError);
    EXPECT_THROW(fm::parseNumber("2", "x", 3, 9), fm::UsageError);
    EXPECT_EQ(fm::parseNumber("7", "x", 0, 7), 7u);
    for (const char* wrong : {"8", "9", "07x", "70"}) EXPECT_THROW(fm::parseNumber(wrong, "x", 0, 7), fm::UsageError) << wrong;
    EXPECT_THROW(fm::parseNumber("0xF", "x", 0, 14, true), fm::UsageError);
}

TEST(Help, IsOnStandardOutput) {
    for (const std::string& tool : fm::toolNames()) {
        for (const char* option : {"-h", "--help"}) {
            const Result result = run(tool, {option});
            EXPECT_EQ(result.status, 0);
            EXPECT_EQ(result.err, "");
            EXPECT_EQ(result.out.find("Usage: " + tool + " "), 0u);
            for (const char* part : {"--help", "--version", "--strict", "--no-clobber", "Example:\n  "}) EXPECT_NE(result.out.find(part), std::string::npos) << tool << part;
            std::istringstream lines(result.out);
            for (std::string text; std::getline(lines, text);) EXPECT_LE(text.size(), 110u) << text;
        }
        EXPECT_EQ(run(tool, {"--version"}).out, tool + " " FM_VERSION "\n");
        const Result nothing = run(tool, {});
        EXPECT_EQ(nothing.status, 2);
        EXPECT_EQ(nothing.out, "");
        EXPECT_EQ(nothing.err.find(tool + ": "), 0u);
        EXPECT_EQ(run(tool, {"a", "b", "c", "d"}).status, 2);
        EXPECT_EQ(run(tool, {"a", "--nonsense"}).status, 2);
    }
    EXPECT_EQ(run("nothing", {}).status, 2);
}

TEST_F(Tools, EveryModeByNumberWordAndOption) {
    const std::vector<std::string> words = {"vgmck-opl2", "vgmck-opl3", "sion-opl", "sion-opn", "sion-opm", "sion-opx", "sion-ma3"};
    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string number = std::to_string(i + 1);
        EXPECT_EQ(run("bnk2mml", {path("demo.bnk"), path("out.txt"), number}).status, 0);
        const std::string text = content("out.txt");
        EXPECT_FALSE(text.empty());
        EXPECT_EQ(run("bnk2mml", {path("demo.bnk"), "-", words[i]}).out, text);
        EXPECT_EQ(run("bnk2mml", {"--to", words[i], path("demo.bnk")}).out, text);
        EXPECT_EQ(run("bnk2mml", {path("demo.bnk"), "--to=" + number}).out, text);
    }
    EXPECT_EQ(run("bnk2mml", {path("demo.bnk")}).out, run("bnk2mml", {path("demo.bnk"), "--to=1"}).out);
}

TEST_F(Tools, AWrongModeTouchesNoFile) {
    writeFile(directory / "out.txt", "old");
    for (const char* mode : {"0", "8", "1x", "3.5", "+4", "", "-1", "01", "SION-OPL", "opn"}) {
        const Result result = run("bnk2mml", {path("demo.bnk"), path("out.txt"), "--", mode});
        EXPECT_EQ(result.status, 2) << mode;
        EXPECT_NE(result.err.find("4 sion-opn"), std::string::npos);
        EXPECT_EQ(result.out, "");
        EXPECT_EQ(run("bnk2mml", {path("demo.bnk"), path("out.txt"), std::string("--to=") + mode}).status, 2) << mode;
    }
    EXPECT_EQ(run("bnk2mml", {path("demo.bnk"), path("out.txt"), "1", "--to", "2"}).status, 2);
    EXPECT_EQ(content("out.txt"), "old");
}

TEST_F(Tools, BothKindsOfBankGiveTheSame) {
    const std::string names = "--select=0-3,5-9";
    EXPECT_EQ(run("ibk2mml", {path("demo.ibk"), names, "-q"}).out.substr(31), run("bnk2mml", {path("demo.bnk"), "-q"}).out.substr(31));
    EXPECT_EQ(run("ibk2opl", {path("demo.ibk"), "-", names, "-q"}).out, run("bnk2opl", {path("demo.bnk"), "-", "-q"}).out);
    EXPECT_EQ(run("ibk2opl", {path("demo.ibk"), "-", "-q"}).out.size(), 128u * 28);
    for (const char* option : {"-header", "--header"}) {
        const Result result = run("ibk2opl", {path("demo.ibk"), "-", option, "-q"});
        EXPECT_EQ(count(result.out, "    { 0x"), 128u);
        EXPECT_NE(result.out.find("{  7, 36},\n"), std::string::npos); // the note of KICK
        EXPECT_NE(run("ibk2opl", {option, path("demo.ibk"), "-", "--first", "100", "-q"}).out.find("    {100,  0}, {101,  0}"), std::string::npos);
    }
    EXPECT_EQ(run("ibk2opl", {path("demo.ibk"), "-", "--first=1"}).status, 2);
}

TEST_F(Tools, List) {
    const Result bnk = run("bnk2mml", {path("demo.bnk"), "--list"});
    EXPECT_EQ(bnk.status, 0);
    EXPECT_EQ(bnk.err, "");
    EXPECT_EQ(count(bnk.out, "\n"), 11u);
    EXPECT_NE(bnk.out.find("\n    0  DEMO       yes     melodic\n"), std::string::npos) << bnk.out;
    EXPECT_NE(bnk.out.find("\n    4             no      melodic\n"), std::string::npos);
    EXPECT_NE(bnk.out.find("\n    9  HIHAT      yes     hi-hat\n"), std::string::npos);
    for (const std::string& tool : kBankTools) {
        EXPECT_EQ(run(tool, {bank(tool), "-l", "-s", "flute"}).out, "   No  Name       In use  Kind\n    1  FLUTE      yes     melodic\n");
        EXPECT_EQ(run(tool, {bank(tool), path("x"), "--list"}).status, 2);
    }
    EXPECT_EQ(names().size(), 4u);
}

TEST_F(Tools, Select) {
    const auto chosen = [&](const std::vector<std::string>& options) {
        std::vector<std::string> arguments = {path("demo.bnk"), "--to=sion-opl", "-q"};
        arguments.insert(arguments.end(), options.begin(), options.end());
        const Result result = run("bnk2mml", arguments);
        EXPECT_EQ(result.status, 0) << result.err;
        std::string names;
        std::istringstream lines(result.out);
        int number = -1;
        for (std::string line; std::getline(lines, line);)
            if (line.compare(0, 5, "#OPL@") == 0) {
                const int now = std::stoi(line.substr(5));
                EXPECT_TRUE(number < 0 || now == number + 1) << line;
                number = now;
                names += line.substr(line.find("//") == std::string::npos ? line.size() : line.find("//") + 2);
            }
        return names;
    };
    EXPECT_EQ(chosen({}), " DEMO FLUTE BELL ORGAN BASS PLUCK KICK SNARE HIHAT");
    EXPECT_EQ(chosen({"--select=3-6"}), " ORGAN BASS PLUCK");
    EXPECT_EQ(chosen({"--select=9,0-1,1"}), " DEMO FLUTE HIHAT");
    EXPECT_EQ(chosen({"--select=pLuCk,2"}), " BELL PLUCK");
    EXPECT_EQ(chosen({"--select=8-255"}), " SNARE HIHAT");
    EXPECT_EQ(chosen({"--select=4"}), "");
    EXPECT_EQ(chosen({"--melodic-only"}), " DEMO FLUTE BELL ORGAN BASS PLUCK");
    EXPECT_EQ(chosen({"--melodic-only", "--select=5-9"}), " BASS PLUCK");
    for (const char* wrong : {"", ",", "1,", "10", "10-20", "3-1", "1-", "-1", "x", "1-x", "99999999999999999999"}) {
        const Result result = run("bnk2mml", {path("demo.bnk"), std::string("--select=") + wrong});
        EXPECT_EQ(result.status, 2) << wrong;
        EXPECT_NE(result.err.find("--select"), std::string::npos) << wrong;
    }
    EXPECT_NE(run("bnk2mml", {path("demo.bnk"), "-s4"}).err.find("1 instrument is marked as free and left out (--all takes them) (4)"), std::string::npos);
}

TEST_F(Tools, FreeRecordsNeedAll) {
    raw::File file = raw::plainFile(std::vector<raw::Record>(5));
    for (const std::size_t i : {0u, 2u, 4u}) file.names[i].flag = 0;
    writeFile(directory / "five.bnk", file.bytes());
    const Result two = run("bnk2opl", {path("five.bnk"), "-", "-v"});
    EXPECT_EQ(two.out.size(), 2u * 28);
    EXPECT_EQ(two.err, "bnk2opl: 5 records, 2 in use, 2 converted, 3 skipped\n");
    EXPECT_EQ(run("bnk2opl", {path("five.bnk"), "-", "--all"}).out.size(), 5u * 28);
    EXPECT_EQ(run("bnk2opl", {path("five.bnk"), "-"}).err, "");
    writeFile(directory / "one.bnk", raw::plainFile({raw::demo()}).bytes());
    EXPECT_EQ(run("bnk2opl", {path("one.bnk"), "-", "-v"}).err, "bnk2opl: 1 record, 1 in use, 1 converted, 0 skipped\n");
}

TEST_F(Tools, First) {
    const std::string text = run("bnk2mml", {path("demo.bnk"), "--first", "20", "-q"}).out;
    EXPECT_NE(text.find("@x20 = { ; DEMO"), std::string::npos);
    EXPECT_NE(text.find("@x24 = { ; BASS"), std::string::npos);
    EXPECT_EQ(run("bnk2mml", {path("demo.bnk"), "--first=256"}).status, 2);
    const Result late = run("bnk2mml", {path("demo.bnk"), "--first=250"});
    EXPECT_EQ(late.status, 1);
    EXPECT_NE(late.err.find("--select"), std::string::npos);
}

TEST_F(Tools, ManyInstruments) {
    writeNumbered("big.bnk", 600);
    const Result refused = run("bnk2mml", {path("big.bnk"), path("song.v1.txt")});
    EXPECT_EQ(refused.status, 1);
    EXPECT_NE(refused.err.find("--select"), std::string::npos);
    EXPECT_NE(refused.err.find("--split"), std::string::npos);
    EXPECT_EQ(names().size(), 5u);

    EXPECT_EQ(run("bnk2mml", {path("big.bnk"), path("song.v1.txt"), "--split", "--to=sion-opm"}).status, 0);
    EXPECT_EQ(names().size(), 8u);
    EXPECT_EQ(count(content("song.v1-1.txt"), "#OPM@"), 256u);
    EXPECT_EQ(count(content("song.v1-2.txt"), "#OPM@"), 256u);
    EXPECT_EQ(count(content("song.v1-3.txt"), "#OPM@"), 88u);
    EXPECT_NE(content("song.v1-3.txt").find("#OPM@0{1 0 // I512\n"), std::string::npos);
    EXPECT_EQ(run("bnk2mml", {path("big.bnk"), path("few.txt"), "--split", "-s0-9"}).status, 0);
    EXPECT_EQ(count(content("few.txt"), "@x"), 10u);
    EXPECT_EQ(run("bnk2mml", {path("big.bnk"), "--split"}).status, 2);
    fs::create_directory(directory / "a.b");
    EXPECT_EQ(run("bnk2mml", {path("big.bnk"), path("a.b/song"), "--split", "--first=200"}).status, 0);
    EXPECT_TRUE(fs::exists(directory / "a.b/song-01"));
    EXPECT_TRUE(fs::exists(directory / "a.b/song-11"));
    EXPECT_EQ(run("bnk2opl", {path("big.bnk"), "-"}).out.size(), 600u * 28);
}

TEST_F(Tools, SbiFilesHaveTheNumbersOfTheRecords) {
    const Result result = run("bnk2sbi", {path("demo.bnk")});
    EXPECT_EQ(result.status, 0);
    EXPECT_EQ(result.err, "");
    std::vector<std::string> expected = {"demo.bin", "demo.bnk"};
    for (const int i : {0, 1, 2, 3, 5, 6, 7, 8, 9}) expected.push_back("demo.bnk_" + std::to_string(i) + ".sbi");
    expected.insert(expected.end(), {"demo.csv", "demo.ibk"});
    EXPECT_EQ(names(), expected);
    for (const int i : {0, 5, 9}) EXPECT_EQ(content("demo.bnk_" + std::to_string(i) + ".sbi").size(), 52u);
    EXPECT_EQ(content("demo.bnk_5.sbi").substr(4, 5), std::string("BASS\0", 5));

    fs::create_directory(directory / "out");
    EXPECT_EQ(run("ibk2sbi", {path("demo.ibk"), path("out")}).status, 0);
    EXPECT_EQ(readFile(directory / "out/demo.ibk_5.sbi"), content("demo.bnk_5.sbi"));
    EXPECT_EQ(run("bnk2sbi", {path("demo.bnk"), path("out"), "--first=40", "-s5"}).status, 0);
    EXPECT_EQ(readFile(directory / "out/demo.bnk_40.sbi"), content("demo.bnk_5.sbi"));
    EXPECT_EQ(run("bnk2sbi", {path("demo.bnk"), path("missing")}).status, 1);
    EXPECT_EQ(run("bnk2sbi", {path("demo.bnk"), "-"}).status, 2);
}

TEST_F(Tools, SbiFilesWithNames) {
    raw::File file = raw::plainFile(std::vector<raw::Record>(1002));
    file.names[0].name = "A/B\\C:D*E";
    file.names[1].name = "?\"<>|x";
    file.names[2].name = "a\nb";
    file.names[3].name = "\x84";
    file.names[4].name = "";
    file.names[5].name = "SAME", file.names[6].name = "SAME";
    file.names[7].name = "..";
    writeFile(directory / "names.bnk", file.bytes());
    fs::create_directory(directory / "out");
    EXPECT_EQ(run("bnk2sbi", {path("names.bnk"), path("out"), "--by-name"}).status, 0);
    for (const char* name : {"0000-A_B_C_D_E.sbi", "0001-_____x.sbi", "0002-a\xE2\x97\x99" "b.sbi", "0003-\xC3\xA4.sbi", "0004.sbi", "0005-SAME.sbi", "0006-SAME.sbi",
                             "0007-...sbi", "1001-I1001.sbi"})
        EXPECT_TRUE(fs::exists(fs::u8path((directory / "out" / name).string()))) << name;
    EXPECT_EQ(std::distance(fs::directory_iterator(directory / "out"), fs::directory_iterator()), 1002);
    EXPECT_EQ(run("bnk2sbi", {path("demo.bnk"), "--by-name", "-s", "flute"}).status, 0);
    EXPECT_TRUE(fs::exists(directory / "001-FLUTE.sbi"));
}

TEST_F(Tools, AllFilesOrNone) {
    fs::create_directory(directory / "demo.bnk_7.sbi"); // stands in the way of the seventh
    writeFile(directory / "demo.bnk_0.sbi", "old");
    const Result result = run("bnk2sbi", {path("demo.bnk")});
    EXPECT_EQ(result.status, 1);
    EXPECT_NE(result.err.find("demo.bnk_7.sbi: this is a directory"), std::string::npos);
    EXPECT_EQ(content("demo.bnk_0.sbi"), "old");
    EXPECT_EQ(names().size(), 6u);
}

TEST_F(Tools, StandardInputAndOutput) {
    const std::string bnk = content("demo.bnk");
    EXPECT_EQ(run("bnk2opl", {"-", "-"}, bnk).out, run("bnk2opl", {path("demo.bnk"), "-"}).out);
    EXPECT_NE(run("bnk2mml", {"-"}, bnk).out.find("Patches from standard input\n"), std::string::npos);
    EXPECT_EQ(run("csvtowjini", {"-"}, content("demo.csv")).out, run("csvtowjini", {path("demo.csv")}).out);
    EXPECT_EQ(run("opndumper", {"-", "--fmmidi", "-"}, content("demo.bin")).out, run("opndumper", {path("demo.bin"), "--fmmidi=-"}).out);
    EXPECT_EQ(run("opndumper", {path("demo.bin"), "--fmmidi=-", "--opm=-"}).status, 2);
    EXPECT_EQ(run("opndumper", {path("demo.bin"), "--list", "--opm=-"}).status, 2);
    EXPECT_EQ(run("bnk2mml", {"-"}, "").err, "bnk2mml: standard input: the file is empty\n");
    EXPECT_EQ(run("fmdemo", {"bnk", "-"}).out, bnk);
}

TEST_F(Tools, WrongInput) {
    writeFile(directory / "empty", "");
    writeFile(directory / "text.bnk", "This is only a text, and it is long enough to be a header.");
    writeFile(directory / "short.bnk", content("demo.bnk").substr(0, 300));
    writeFile(directory / "short.ibk", "IBK\x1A" + std::string(96, 'x'));
    writeFile(directory / "out", "old");
    const std::vector<std::vector<std::string>> outputs = {{path("out")}, {path("out")}, {}, {path("out")}, {path("out")}, {}};
    for (std::size_t i = 0; i < kBankTools.size(); ++i)
        for (const char* input : {"empty", "text.bnk", "short.bnk", "short.ibk", "missing", "."}) {
            std::vector<std::string> arguments = {path(input)};
            arguments.insert(arguments.end(), outputs[i].begin(), outputs[i].end());
            const Result result = run(kBankTools[i], arguments);
            EXPECT_EQ(result.status, 1) << kBankTools[i] << " " << input;
            EXPECT_EQ(result.out, "");
            EXPECT_EQ(result.err.find(kBankTools[i] + ": " + path(input) + ": "), 0u) << result.err;
            EXPECT_EQ(count(result.err, "\n"), 1u) << result.err;
        }
    EXPECT_EQ(content("out"), "old");
    EXPECT_NE(run("bnk2mml", {path("short.bnk")}).err.find("need a file of 448 bytes, but it has only 300"), std::string::npos);
    EXPECT_NE(run("ibk2opl", {path("short.ibk"), "-"}).err.find("has 3204 bytes, but the file has only 100"), std::string::npos);
    EXPECT_NE(run("bnk2mml", {path("missing")}).err.find("there is no such file"), std::string::npos);
    EXPECT_NE(run("bnk2mml", {path(".")}).err.find("this is a directory"), std::string::npos);
}

TEST_F(Tools, StrictWritesNothing) {
    writeFile(directory / "out", "old");
    const Result strict = run("bnk2mml", {path("demo.bnk"), path("out"), "--strict"});
    EXPECT_EQ(strict.status, 3);
    EXPECT_NE(strict.err.find("1 instrument uses waveforms 4 to 7"), std::string::npos);
    EXPECT_EQ(content("out"), "old");
    const Result quiet = run("bnk2mml", {path("demo.bnk"), path("out"), "--strict", "-q"});
    EXPECT_EQ(quiet.status, 3);
    EXPECT_EQ(quiet.err, "bnk2mml: nothing is written because of --strict\n");
    EXPECT_EQ(content("out"), "old");
    EXPECT_EQ(run("bnk2mml", {path("demo.bnk"), path("out"), "--strict", "-s0"}).status, 0);
    EXPECT_NE(content("out"), "old");
    EXPECT_EQ(run("bnk2mml", {path("demo.bnk"), path("out"), "-q"}).err, "");
}

TEST_F(Tools, WarningsAreAboutConvertedInstruments) {
    std::string bank = content("demo.bnk");
    const std::size_t records = 28 + 10 * 12;
    bank[records + 4 * 30 + 5] = 16; // the attack of the free record
    bank[records + 9 * 30 + 5] = 16;
    writeFile(directory / "cut.bnk", bank);
    const std::string warning = " above their range; only the bits that belong to them are used ";
    for (const std::vector<std::string>& options : {std::vector<std::string>{"-s0"}, {"-s4"}, {"--melodic-only"}, {"--list"}})
        for (const char* tool : {"bnk2opl", "bnk2sbi", "bnk2mml"}) {
            std::vector<std::string> arguments = options;
            arguments.push_back(path("cut.bnk"));
            if (tool == std::string("bnk2opl") && options[0] != "--list") arguments.push_back("-");
            EXPECT_EQ(run(tool, arguments).err.find("range"), std::string::npos) << tool << options[0];
        }
    EXPECT_EQ(run("bnk2opl", {path("cut.bnk"), "-", "-s0", "--strict"}).status, 0);
    EXPECT_NE(run("bnk2opl", {path("cut.bnk"), "-"}).err.find("1 instrument has values" + warning + "(9 \"HIHAT\")"), std::string::npos);
    EXPECT_NE(run("bnk2opl", {path("cut.bnk"), "-", "--all"}).err.find("2 instruments have values" + warning + "(4, 9 \"HIHAT\")"), std::string::npos);
}

TEST_F(Tools, InputAndOutputHaveToDiffer) {
    const std::string before = content("demo.bnk");
    const Result same = run("bnk2opl", {path("demo.bnk"), path("demo.bnk"), "-q"});
    EXPECT_EQ(same.status, 1);
    EXPECT_NE(same.err.find("this is the input file"), std::string::npos);
    EXPECT_EQ(run("bnk2opl", {path("demo.bnk"), path("./demo.bnk")}).status, 1);
    std::error_code error;
    fs::create_symlink(directory / "demo.bnk", directory / "link", error);
    if (!error) {
        EXPECT_EQ(run("bnk2opl", {path("demo.bnk"), path("link")}).status, 1);
    }
    fs::create_hard_link(directory / "demo.bnk", directory / "hard", error);
    if (!error) {
        EXPECT_EQ(run("bnk2opl", {path("demo.bnk"), path("hard")}).status, 1);
    }
    EXPECT_EQ(content("demo.bnk"), before);
    EXPECT_NE(run("opndumper", {path("demo.bin"), "--opm", path("x"), "--fmmidi", path("./x")}).err.find("two outputs have the same name"), std::string::npos);
    EXPECT_FALSE(fs::exists(directory / "x"));
}

TEST_F(Tools, ExistingFiles) {
    writeFile(directory / "out", "old");
    fs::permissions(directory / "out", fs::perms::owner_read | fs::perms::owner_write);
    const Result kept = run("bnk2opl", {path("demo.bnk"), path("out"), "--no-clobber", "-q"});
    EXPECT_EQ(kept.status, 1);
    EXPECT_NE(kept.err.find("exists already"), std::string::npos);
    EXPECT_EQ(content("out"), "old");
    EXPECT_EQ(run("bnk2opl", {path("demo.bnk"), path("out")}).status, 0);
    EXPECT_EQ(content("out").size(), 9u * 28);
    EXPECT_EQ(fs::status(directory / "out").permissions(), fs::perms::owner_read | fs::perms::owner_write);
    EXPECT_EQ(run("bnk2opl", {path("demo.bnk"), path("new"), "--no-clobber"}).status, 0);

    std::error_code error;
    fs::create_symlink("target", directory / "link", error); // a link to a file that does not exist yet
    if (!error) {
        EXPECT_EQ(run("bnk2opl", {path("demo.bnk"), path("link")}).status, 0);
        EXPECT_TRUE(fs::is_symlink(directory / "link"));
        EXPECT_EQ(content("target"), content("out"));
    }
    EXPECT_NE(run("bnk2opl", {path("demo.bnk"), path("no/out")}).err.find("the directory does not exist"), std::string::npos);
    EXPECT_NE(run("bnk2opl", {path("demo.bnk"), directory.string()}).err.find("this is a directory"), std::string::npos);
    EXPECT_EQ(run("bnk2opl", {path("demo.bnk"), ""}).status, 2);
    EXPECT_EQ(run("bnk2sbi", {path("demo.bnk"), ""}).status, 2);
    EXPECT_EQ(run("bnk2mml", {""}).status, 2);
    for (const std::string& name : names()) EXPECT_EQ(name.find(".fm"), std::string::npos);
}

TEST_F(Tools, NamesWithBlanksAndLetters) {
    const std::string name = "M\xC3\xB6" "bel und \xE7\x8C\xAB.bnk";
    fs::copy_file(directory / "demo.bnk", directory / fs::u8path(name));
    const std::string input = (directory / fs::u8path(name)).u8string();
    EXPECT_EQ(run("bnk2mml", {input, (directory / fs::u8path("\xC3\xA4 1.txt")).u8string()}).status, 0);
    EXPECT_NE(readFile(directory / fs::u8path("\xC3\xA4 1.txt")).find("Patches from " + name + "\n"), std::string::npos);
    EXPECT_EQ(run("bnk2sbi", {input, "-s0"}).status, 0);
    EXPECT_TRUE(fs::exists(directory / fs::u8path(name + "_0.sbi")));
}

TEST_F(Tools, TableOptions) {
    EXPECT_EQ(run("csvtowjini", {path("demo.csv"), "-o", path("list.ini"), "-v"}).err, "csvtowjini: 4 lines used, 0 left out, 2 sets, 3 banks, 4 patches\n");
    EXPECT_EQ(content("list.ini"), run("csvtowjini", {path("demo.csv")}).out);
    EXPECT_NE(run("csvtowjini", {path("demo.csv"), "--prefix=Mine"}).out.find("Set1=Mine Keys:Room\n"), std::string::npos);

    const std::string head = "Type,Bank,Name,MSB,LSB,PC\nA,B,one,1,2,3\n";
    writeFile(directory / "latin.csv", head + "A,B,Fl\xF6te,1,2,4\n");
    const Result wrong = run("csvtowjini", {path("latin.csv")});
    EXPECT_EQ(wrong.status, 1);
    EXPECT_NE(wrong.err.find("latin.csv: line 3 has bytes that are not utf-8; --encoding NAME"), std::string::npos) << wrong.err;
    EXPECT_NE(run("csvtowjini", {path("latin.csv"), "--encoding", "latin1"}).out.find("4=Fl\xC3\xB6te\n"), std::string::npos);
    EXPECT_EQ(run("csvtowjini", {path("latin.csv"), "--encoding", "klingon"}).status, 2);
    EXPECT_EQ(run("csvtowjini", {path("demo.csv"), "--encoding="}).status, 2);

    writeFile(directory / "bad.csv", head + "A,B,two,1,2\nA,B,three,1,2,5\n");
    const Result bad = run("csvtowjini", {path("bad.csv")});
    EXPECT_EQ(bad.status, 1);
    EXPECT_EQ(bad.out, "");
    EXPECT_NE(bad.err.find("bad.csv: line 3: 5 fields instead of 6"), std::string::npos);
    const Result skipped = run("csvtowjini", {path("bad.csv"), "--skip-bad"});
    EXPECT_EQ(skipped.status, 0);
    EXPECT_NE(skipped.err.find("1 line is left out"), std::string::npos);
    EXPECT_NE(skipped.out.find("3=one\n5=three\n"), std::string::npos);
    EXPECT_EQ(run("csvtowjini", {path("bad.csv"), "--skip-bad", "--strict"}).status, 3);
}

TEST_F(Tools, OpnOptions) {
    const Result list = run("opndumper", {path("demo.bin"), "--list"});
    EXPECT_EQ(list.status, 0);
    EXPECT_EQ(count(list.out, "Instrument "), 3u);
    EXPECT_EQ(names().size(), 4u); // no file is written

    EXPECT_EQ(run("opndumper", {path("demo.bin"), "--fmmidi", path("p.txt"), "--opm", path("p.opm"), "-q"}).status, 0);
    EXPECT_EQ(count(content("p.txt"), "@"), 3u);
    EXPECT_EQ(count(content("p.opm"), "@:"), 3u);
    EXPECT_NE(content("p.opm").find("CH: 64 3 4 1 0 24 0\n"), std::string::npos); // two operators are off
    EXPECT_NE(content("p.txt").find("\n0 0 0 0 0 127 0 0 0 0\n0 0 0 0 0 127 0 0 0 0\n"), std::string::npos);
    EXPECT_EQ(run("opndumper", {path("demo.bin"), "--opm", path("w.opm"), "--crlf", "-q"}).status, 0);
    EXPECT_EQ(count(content("w.opm"), "\r\n"), count(content("p.opm"), "\n"));

    writeFile(directory / "driver", std::string(8192, 'x') + content("demo.bin") + "yyy");
    const std::string all = run("opndumper", {path("demo.bin"), "--fmmidi=-", "-q"}).out;
    EXPECT_EQ(run("opndumper", {path("driver"), "--offset", "0x2000", "--fmmidi=-", "-q"}).out, all);
    EXPECT_EQ(run("opndumper", {path("driver"), "--offset=8192", "--count=3", "--fmmidi=-", "-q"}).out, all);
    EXPECT_EQ(count(run("opndumper", {path("driver"), "--offset=8256", "--count=1", "--fmmidi=-", "-q"}).out, "@"), 1u);
    EXPECT_EQ(run("opndumper", {path("driver"), "--offset=9000", "--fmmidi=-"}).status, 1);
    EXPECT_NE(run("opndumper", {path("driver"), "--list"}).err.find("does not look like instrument data"), std::string::npos);
    for (const char* wrong : {"--offset=x", "--offset=-1", "--count=0", "--count=1x", "--crlf"})
        EXPECT_EQ(run("opndumper", {path("demo.bin"), wrong}).status, 2) << wrong;
}

TEST_F(Tools, Demo) {
    for (const auto& kind : {std::make_pair("bnk", "demo.bnk"), std::make_pair("ibk", "demo.ibk"), std::make_pair("pc98", "demo.bin"), std::make_pair("csv", "demo.csv")}) {
        EXPECT_EQ(run("fmdemo", {kind.first, path("new")}).status, 0);
        EXPECT_EQ(content("new"), content(kind.second));
    }
    EXPECT_EQ(run("fmdemo", {"xyz", path("new")}).status, 2);
    EXPECT_EQ(run("fmdemo", {"bnk"}).status, 2);
}

TEST_F(Tools, TheLimitOfTheInput) {
    std::ofstream file(directory / "huge", std::ios::binary);
    file.seekp(64 << 20);
    file.put('x');
    file.close();
    const Result result = run("bnk2mml", {path("huge")});
    EXPECT_EQ(result.status, 1);
    EXPECT_NE(result.err.find("larger than 64 MiB"), std::string::npos);
}
