#include <algorithm>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <sstream>

#include <gtest/gtest.h>

#include "formats/opn.hpp"
#include "formats/patch_table.hpp"
#include "model/demo.hpp"

using namespace fm;

namespace {

bool contains(const std::vector<std::string>& lines, const std::string& part) {
    return std::any_of(lines.begin(), lines.end(), [&](const std::string& line) { return line.find(part) != std::string::npos; });
}

std::string messageOf(const std::function<void()>& work) {
    try {
        work();
    } catch (const FormatError& error) {
        return error.what();
    }
    return "";
}

// Each operator has other values, so that a wrong order is noticed.
std::string exampleRecord() {
    const unsigned char bytes[50] = {0x2c, 0x00, 0x05, 0x0a, 0x1f, 0x0f, 0x14, 0x15, 0x16, 0x17, 0x02, 0x1f, 0x1e, 0x1d, 0x1c, 0x09, 0x08,
                                     0x09, 0x0a, 0x0b, 0x64, 0x0f, 0x0e, 0x0d, 0x0c, 0x21, 0x64, 0x5a, 0x50, 0x7f, 0x2c, 0x00, 0x01, 0x02,
                                     0x03, 0x06, 0x01, 0x02, 0x03, 0x04, 0x00, 0x00, 0x03, 0x05, 0x07, 0x00, 0x00, 0x01, 0x02, 0x03};
    std::string record(reinterpret_cast<const char*>(bytes), sizeof bytes);
    record.resize(64, '\0');
    return record;
}

std::vector<int> numbers(const std::string& text) {
    std::vector<int> result;
    std::istringstream words(text);
    std::string word;
    while (words >> word) result.push_back(std::stoi(word));
    return result;
}

std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> result;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) result.push_back(line);
    return result;
}

std::string repeated(const std::string& text, std::size_t count) {
    std::string result;
    for (std::size_t i = 0; i < count; ++i) result += text;
    return result;
}

} // namespace

TEST(Opn, TheExampleForFmmidi) {
    Report report;
    const std::vector<OpnInstrument> got = readPc98(exampleRecord(), 0, 0, report);
    EXPECT_TRUE(report.warnings().empty());
    EXPECT_EQ(writeFmmidi(got, report), "@0\n4 5 2\n31 11 0 7 0 27 0 1 0 0\n21 9 2 5 2 47 2 3 5 2\n26 10 1 6 1 37 1 2 3 1\n0 8 3 4 3 0 3 4 7 3\n\n\n");
    EXPECT_TRUE(contains(report.warnings(), "FMMIDI takes only its waveform"));
    EXPECT_EQ(writePc98(got), exampleRecord());
}

TEST(Opn, TheExampleForVopm) {
    Report report;
    const std::vector<OpnInstrument> got = readPc98(exampleRecord(), 0, 0, report);
    std::vector<std::string> lines = linesOf(writeVopm(got, "x\ny", false, report));
    EXPECT_EQ(lines.front(), "// Patches from x_y");
    lines.erase(std::remove_if(lines.begin(), lines.end(), [](const std::string& line) { return line.empty() || line.compare(0, 2, "//") == 0; }), lines.end());
    const std::vector<std::string> expected = {"@:0 Instrument 0",
                                               "LFO: 100 44 33 2 0",
                                               "CH: 64 5 4 3 6 120 0",
                                               "M1: 31 11 0 7 0 27 0 1 0 0 0",
                                               "C1: 21 9 2 5 2 47 2 3 5 0 128",
                                               "M2: 26 10 1 6 1 37 1 2 3 0 128",
                                               "C2: 0 8 3 4 3 0 3 4 7 0 128"};
    EXPECT_EQ(lines, expected);
    EXPECT_TRUE(contains(report.warnings(), "has a delay of the LFO"));
    EXPECT_TRUE(contains(report.warnings(), "different sensitivities"));

    const std::string lf = writeVopm(got, "x", false, report);
    const std::string crlf = writeVopm(got, "x", true, report);
    EXPECT_EQ(std::count(crlf.begin(), crlf.end(), '\r'), std::count(lf.begin(), lf.end(), '\n'));
    std::string back;
    std::copy_if(crlf.begin(), crlf.end(), std::back_inserter(back), [](char c) { return c != '\r'; });
    EXPECT_EQ(back, lf);
}

TEST(Opn, OperatorsThatAreOff) {
    // The switches stand in the order 1, 3, 2, 4, like all groups.
    const int places[4] = {0, 2, 1, 3};
    for (int off = 0; off < 4; ++off) {
        std::string record = exampleRecord();
        record[5] = static_cast<char>(0x0F & ~(1 << places[off]));
        Report report;
        const std::vector<OpnInstrument> got = readPc98(record, 0, 0, report);
        const std::vector<std::string> fmmidi = linesOf(writeFmmidi(got, report));
        const int levels[4] = {27, 47, 37, 0};
        for (int i = 0; i < 4; ++i) EXPECT_EQ(numbers(fmmidi[static_cast<std::size_t>(2 + i)])[5], i == off ? 127 : levels[i]);
        const int mask = 120 - (8 << off);
        EXPECT_NE(writeVopm(got, "x", false, report).find("CH: 64 5 4 3 6 " + std::to_string(mask) + " 0\n"), std::string::npos);
    }
}

TEST(Opn, EveryValueOfEveryByte) {
    // largest value, stored as difference, column in the text for FMMIDI
    struct Group {
        int at, largest;
        bool inverted;
        std::size_t column;
    };
    const Group groups[] = {{1, 31, true, 0},   {6, 31, true, 1},   {11, 31, true, 2},  {16, 15, true, 3}, {21, 15, true, 4},
                            {26, 127, true, 5}, {31, 3, false, 6},  {36, 15, false, 7}, {41, 7, false, 8}, {46, 3, false, 9}};
    const std::size_t lineOfPlace[4] = {2, 4, 3, 5}; // operator 1, 3, 2, 4
    std::string base(64, '\0');
    base[5] = 0x0F;
    for (const Group& group : groups)
        for (int place = 0; place < 4; ++place)
            for (int value = 0; value < 256; ++value) {
                std::string record = base;
                record[static_cast<std::size_t>(group.at + place)] = static_cast<char>(value);
                Report report;
                const std::vector<std::string> lines = linesOf(writeFmmidi(readPc98(record, 0, 0, report), report));
                for (std::size_t line = 2; line < 6; ++line) {
                    std::vector<int> expected = {31, 31, 31, 15, 15, 127, 0, 0, 0, 0};
                    const int used = value % (group.largest + 1);
                    if (line == lineOfPlace[place]) expected[group.column] = group.inverted ? group.largest - used : used;
                    ASSERT_EQ(numbers(lines[line]), expected) << "byte " << group.at + place << ", value " << value;
                }
                EXPECT_EQ(contains(report.warnings(), "above their range"), value > group.largest);
            }
    for (int value = 0; value < 256; ++value) {
        std::string record = base;
        record[0] = static_cast<char>(value);
        record[10] = static_cast<char>(value);
        Report report;
        EXPECT_EQ(numbers(linesOf(writeFmmidi(readPc98(record, 0, 0, report), report))[1]), (std::vector<int>{value % 8, value / 8 % 8, value}));
    }
}

TEST(Opn, TheLfoIsLimitedToTheRangesOfVopm) {
    // byte, column in the line, largest value
    struct Setting {
        std::size_t at;
        const char* label;
        std::size_t column;
        int largest;
    };
    for (const Setting& setting : {Setting{20, "LFO: ", 0, 255}, Setting{30, "LFO: ", 1, 127}, Setting{25, "LFO: ", 2, 127}, Setting{10, "LFO: ", 3, 3},
                                   Setting{35, "CH: ", 4, 7}})
        for (int value = 0; value < 256; ++value) {
            std::string record(64, '\0');
            record[setting.at] = static_cast<char>(value);
            Report report;
            const std::string text = writeVopm(readPc98(record, 0, 0, report), "x", false, report);
            const std::size_t at = text.find("\n" + std::string(setting.label)) + std::string(setting.label).size();
            const std::string line = text.substr(at, text.find('\n', at) - at);
            ASSERT_EQ(numbers(line)[setting.column], std::min(value, setting.largest)) << setting.label << value;
            EXPECT_EQ(contains(report.warnings(), "above the range of .OPM"), value > setting.largest);
        }
}

TEST(Opn, NumberOfInstruments) {
    const auto read = [](const std::string& data, std::uint64_t offset, std::uint64_t count, std::vector<std::string>* warnings = nullptr) {
        Report report;
        const std::size_t size = readPc98(data, offset, count, report).size();
        if (warnings != nullptr) *warnings = report.warnings();
        return size;
    };
    std::vector<std::string> warnings;
    for (const std::size_t count : {1u, 10u, 127u, 128u}) {
        EXPECT_EQ(read(repeated(exampleRecord(), count), 0, 0, &warnings), count);
        EXPECT_TRUE(warnings.empty()) << count;
    }
    EXPECT_EQ(read(repeated(exampleRecord(), 129), 0, 0, &warnings), 128u);
    EXPECT_TRUE(contains(warnings, "there is data for 129 instruments; only the first 128 are read"));
    EXPECT_EQ(read(repeated(exampleRecord(), 129), 0, 129, &warnings), 129u);
    EXPECT_TRUE(warnings.empty());
    EXPECT_EQ(read(exampleRecord() + "rest", 0, 0, &warnings), 1u);
    EXPECT_TRUE(contains(warnings, "4 bytes at the end are no complete instrument"));
    EXPECT_EQ(read("junk" + repeated(exampleRecord(), 3) + "more", 4, 2, &warnings), 2u);
    EXPECT_TRUE(warnings.empty());
    EXPECT_EQ(read("junk" + repeated(exampleRecord(), 3), 4, 0), 3u);

    Report report;
    EXPECT_EQ(messageOf([&] { readPc98(std::string(63, 'a'), 0, 0, report); }), "an instrument has 64 bytes, but there are only 63");
    EXPECT_EQ(messageOf([&] { readPc98(exampleRecord(), 1, 0, report); }), "an instrument has 64 bytes, but there are only 63");
    EXPECT_EQ(messageOf([&] { readPc98(exampleRecord(), 65, 0, report); }), "offset 0x41 is behind the end of the file, which has 64 bytes");
    EXPECT_EQ(messageOf([&] { readPc98(exampleRecord(), 0, 2, report); }), "2 instruments are wanted, but there is data for 1 only");
    const std::vector<OpnInstrument> many = readPc98(repeated(exampleRecord(), 129), 0, 129, report);
    EXPECT_EQ(messageOf([&] { writeVopm(many, "x", false, report); }), "129 instruments are too many for .OPM, which holds 128");
}

TEST(Opn, OtherDataIsNoticed) {
    const auto isStrange = [](const std::string& data) {
        Report report;
        readPc98(data, 0, 0, report);
        return contains(report.warnings(), "this does not look like instrument data");
    };
    EXPECT_FALSE(isStrange(exampleRecord()));
    EXPECT_FALSE(isStrange(demoPc98()));
    EXPECT_FALSE(isStrange(repeated(exampleRecord(), 2) + std::string(64, '\0'))); // an empty place
    EXPECT_TRUE(isStrange(std::string(8192, '\0')));
    EXPECT_TRUE(isStrange(std::string(8192, '\xFF')));
    EXPECT_TRUE(isStrange(repeated("The quick brown fox jumps over the lazy dog. ", 100)));
}

TEST(Opn, TheListShowsEachInstrumentOnce) {
    Report report;
    const std::string list = listOpn(readPc98(repeated(exampleRecord(), 3), 0, 0, report));
    std::size_t count = 0;
    for (const std::string& line : linesOf(list)) count += line.compare(0, 11, "Instrument ") == 0 ? 1 : 0;
    EXPECT_EQ(count, 3u);
    EXPECT_NE(list.find("Instrument 2: algorithm 4, feedback 5\n  LFO: waveform 2, delay 9, speed 100, pitch depth 33, amplitude depth 44, pitch sensitivity 6\n"),
              std::string::npos);
}

TEST(Opn, RandomInstrumentsAreReadBack) {
    std::mt19937 random(98);
    const int largest[50] = {63, 31, 31, 31, 31, 15, 31, 31, 31, 31, 255, 31, 31, 31, 31, 255, 15, 15, 15, 15, 255, 15, 15, 15, 15,
                             255, 127, 127, 127, 127, 255, 3, 3, 3, 3, 255, 15, 15, 15, 15, 0, 7, 7, 7, 7, 0, 3, 3, 3, 3};
    std::string data;
    for (int i = 0; i < 128; ++i)
        for (std::size_t k = 0; k < 64; ++k) data += static_cast<char>(k < 50 ? random() % static_cast<unsigned>(largest[k] + 1) : 0);
    Report report;
    EXPECT_EQ(writePc98(readPc98(data, 0, 0, report)), data);
    EXPECT_TRUE(report.warnings().empty());
}

// ---- The table of patches ----

namespace {

struct Result {
    std::string text;
    std::vector<std::string> warnings;
    TableSummary summary;
};

Result convert(const std::string& table, bool skipBad = false, const std::string& prefix = "General MIDI Level 2") {
    Result result;
    Report report;
    result.text = writePatchList(readPatchTable(table, skipBad, report, result.summary), prefix);
    result.warnings = report.warnings();
    return result;
}

const std::string kHead = "Type,Bank,Number,Name,MSB,LSB,PC,Category\n";

// Section -> lines "key=value"; every section may appear only once.
std::map<std::string, std::vector<std::pair<std::string, std::string>>> readIni(const std::string& text) {
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> sections;
    std::string section;
    for (const std::string& line : linesOf(text)) {
        if (line.empty()) continue;
        if (line.front() == '[') {
            EXPECT_EQ(line.back(), ']');
            section = line.substr(1, line.size() - 2);
            EXPECT_EQ(sections.count(section), 0u) << "twice: " << section;
            sections[section];
            continue;
        }
        const std::size_t equals = line.find('=');
        EXPECT_NE(equals, std::string::npos) << line;
        sections[section].emplace_back(line.substr(0, equals), line.substr(equals + 1));
    }
    return sections;
}

// Every name of a set and a bank has to be the name of one section, and every section has a name.
void expectLinked(const std::string& text) {
    const auto sections = readIni(text);
    std::set<std::string> linked = {"List of Patch Sets"};
    for (const auto& section : sections)
        for (const auto& line : section.second) {
            const bool isSet = section.first == "List of Patch Sets" && line.first != "NumSets";
            const bool isBank = section.second.front().second == "Banks" && line.first.compare(0, 4, "Bank") == 0;
            if (!isSet && !isBank) continue;
            EXPECT_EQ(sections.count(line.second), 1u) << line.second;
            EXPECT_TRUE(linked.insert(line.second).second) << line.second;
        }
    EXPECT_EQ(linked.size(), sections.size());
}

} // namespace

TEST(PatchTable, Example) {
    const std::string expected = R"(
[List of Patch Sets]
NumSets=2
Set1=General MIDI Level 2 Keys:Room
Set2=General MIDI Level 2 Beats:Room

[General MIDI Level 2 Keys:Room]
Type=Banks
Method=CC32
Default=0/87
Bank0/87=Keys: Room Bank 0/87
Bank1/87=Keys: Room Bank 1/87

[General MIDI Level 2 Beats:Room]
Type=Banks
Method=CC32
Default=0/86
Bank0/86=Beats: Room Bank 0/86

[Keys: Room Bank 0/87]
Type=Patches
1=Felt Piano
17=Glass Organ

[Keys: Room Bank 1/87]
Type=Patches
8=Clavi, muted

[Beats: Room Bank 0/86]
Type=Patches
1=Small Kit
)";
    const Result result = convert(demoTable());
    EXPECT_EQ(result.text, expected);
    EXPECT_TRUE(result.warnings.empty());
    EXPECT_EQ(result.summary.rows, 4);
    expectLinked(result.text);
}

TEST(PatchTable, TheFirstLineIsOnlySkippedIfItHoldsNames) {
    const std::string rows = demoTable().substr(kHead.size());
    const std::string expected = convert(demoTable()).text;
    EXPECT_EQ(convert(rows).text, expected);
    EXPECT_EQ(convert("\xEF\xBB\xBF" + demoTable()).text, expected);
    EXPECT_EQ(convert("\n\r\n" + demoTable()).text, expected);
    EXPECT_EQ(convert("\xEF\xBB\xBF" + rows).text, expected);
}

TEST(PatchTable, ColumnsAreFoundByName) {
    const Result other = convert("pc,Name,lsb,TYPE,Msb,bank,Color\n5,Harp,2,Strings,3,Hall,red\n");
    EXPECT_NE(other.text.find("[Strings: Hall Bank 2/3]\nType=Patches\n5=Harp\n"), std::string::npos) << other.text;
    const Result seven = convert("Type,Bank,Name,MSB,LSB,PC,Category\nStrings,Hall,Harp,3,2,5,x\n");
    EXPECT_EQ(seven.text, other.text);
    EXPECT_EQ(messageOf([] { convert("Type,Bank,Name,MSB,PC\nA,B,C,1,2\n"); }), "line 1 holds the names of the columns, but these are missing: LSB");
    EXPECT_EQ(messageOf([] { convert("a,b,c,d,e,f,g,h\nA,B,1,C,1,2,3,x\n"); }),
              "line 1 holds the names of the columns, but these are missing: Type, Bank, Name, MSB, LSB, PC");
    EXPECT_EQ(messageOf([] { convert("Type,Bank,Name,MSB,LSB,PC,PC\n"); }), "line 1: there are two columns with the name PC");
}

TEST(PatchTable, BlankLinesQuotesAndLineEnds) {
    const std::string expected = convert(demoTable()).text;
    std::string windows;
    for (const char c : demoTable()) windows += c == '\n' ? "\r\n\r\n" : std::string(1, c);
    EXPECT_EQ(convert(windows).text, expected);
    EXPECT_EQ(convert(demoTable() + ",,,,,,,\n  \n").text, expected);
    const std::string text = convert(kHead + "\"A\",\"B\",1,\"say \"\"hi\"\",\r\nthere\",1,2,3,\n").text;
    EXPECT_NE(text.find("3=say \"hi\", there\n"), std::string::npos) << text;
    EXPECT_EQ(convert(demoTable().substr(0, demoTable().size() - 1)).text, expected); // no line end at the end
    EXPECT_EQ(messageOf([] { convert(kHead + "A,B,1,C,1,2,3,x\nA,B,1,\"C,1,2,4,x\n\n"); }), "line 3: a quotation mark has no end");
}

TEST(PatchTable, WrongNumbers) {
    const auto message = [](const std::string& msb, const std::string& lsb, const std::string& pc) {
        return messageOf([&] { convert(kHead + "A,B,1,C,0,0,1,x\n\nA,B,1,D," + msb + "," + lsb + "," + pc + ",x\n"); });
    };
    EXPECT_EQ(message("127", "127", "128"), "");
    EXPECT_EQ(message("000", "0", "0"), "");
    EXPECT_EQ(message("128", "0", "0"), "line 4: MSB is \"128\", but it has to be a whole number from 0 to 127");
    EXPECT_EQ(message("0", "128", "0"), "line 4: LSB is \"128\", but it has to be a whole number from 0 to 127");
    EXPECT_EQ(message("0", "0", "129"), "line 4: PC is \"129\", but it has to be a whole number from 0 to 128");
    for (const char* bad : {"", "-1", "+1", "1.0", "1x", "0x1", "99999999999999999999", "1 2"})
        EXPECT_EQ(message("0", "0", bad), "line 4: PC is \"" + std::string(bad) + "\", but it has to be a whole number from 0 to 128");
}

TEST(PatchTable, WrongNumberOfFields) {
    const std::string table = kHead + "A,B,1,C,1,2,3,x\nA,B,1,D,1,2,4\nA,B,1,E,1,2,5,x,y\nA,B,1,F,1,2,x,x\nA,B,1,G,1,2,7,x\n";
    EXPECT_EQ(messageOf([&] { convert(table); }), "line 3: 7 fields instead of 8");
    EXPECT_EQ(messageOf([] { convert("A,B\n"); }), "line 1: 2 fields instead of 8");
    const Result result = convert(table, true);
    EXPECT_EQ(result.summary.rows, 2);
    EXPECT_EQ(result.summary.bad, 3);
    EXPECT_EQ(result.warnings, std::vector<std::string>{"3 lines are left out, beginning with line 3: 7 fields instead of 8"});
    EXPECT_NE(result.text.find("Type=Patches\n3=C\n7=G\n"), std::string::npos);
}

TEST(PatchTable, RowsBelongTogetherWhereverTheyAre) {
    const std::string text = convert(kHead + "A,X,1,a,1,0,1,\nB,X,1,b,2,0,1,\nA,X,1,c,1,5,1,\nB,X,1,d,2,0,2,\nA,X,1,e,1,0,9,\nA,Y,1,f,1,0,1,\n").text;
    const auto sections = readIni(text);
    EXPECT_EQ(sections.at("A: X Bank 0/1"), (std::vector<std::pair<std::string, std::string>>{{"Type", "Patches"}, {"1", "a"}, {"9", "e"}}));
    EXPECT_EQ(sections.at("B: X Bank 0/2"), (std::vector<std::pair<std::string, std::string>>{{"Type", "Patches"}, {"1", "b"}, {"2", "d"}}));
    EXPECT_EQ(sections.at("General MIDI Level 2 A:X")[2].second, "0/1");
    EXPECT_EQ(sections.at("List of Patch Sets")[0].second, "3");
    expectLinked(text);
}

TEST(PatchTable, TheLaterOfTwoNamesCounts) {
    const Result result = convert(kHead + "A,B,1,first,1,2,3,\nA,B,1,other,1,2,4,\nA,B,1,second,1,2,3,\n");
    EXPECT_EQ(result.warnings, std::vector<std::string>{"line 4: PC 3 of this bank has a name in line 2 already; the later one counts"});
    EXPECT_NE(result.text.find("3=second\n4=other\n"), std::string::npos);
    std::string many = kHead;
    for (int i = 0; i < 100; ++i) many += "A,B,1,n" + std::to_string(i) + ",1,2,3,\n";
    const Result all = convert(many);
    EXPECT_EQ(all.warnings.size(), 11u);
    EXPECT_EQ(all.warnings.back(), "89 more lines name a patch again");
}

TEST(PatchTable, NamesCannotBreakTheOutput) {
    const Result result = convert(kHead + "\"A]\n[B\",C=D,1,\"x\ny=[z]\",1,2,3,\n");
    EXPECT_NE(result.text.find("Set1=General MIDI Level 2 A) (B:C-D\n"), std::string::npos) << result.text;
    EXPECT_NE(result.text.find("\n[A) (B: C-D Bank 2/1]\nType=Patches\n3=x y=[z]\n"), std::string::npos) << result.text;
    expectLinked(result.text);
    // These would have the same name, at least for programs that ignore capital letters.
    const Result same = convert(kHead + "A,B:C,1,x,1,2,3,\nA:B,C,1,y,1,2,3,\na,b:c,1,z,1,2,3,\n");
    EXPECT_NE(same.text.find("Set2=General MIDI Level 2 A:B:C (2)\nSet3=General MIDI Level 2 a:b:c (3)\n"), std::string::npos) << same.text;
    expectLinked(same.text);
    const Result list = convert(kHead + "Patch,Sets,1,x,1,2,3,\n", false, "List of");
    expectLinked(list.text);
}

TEST(PatchTable, ThousandsOfEqualNames) {
    // '[' becomes '(', so all of these names are the same in the list. If each one had to be compared
    // with all numbers before it, this would take many minutes.
    std::string table;
    for (unsigned i = 0; i < 1u << 16; ++i) {
        for (unsigned bit = 0; bit < 16; ++bit) table += (i >> bit & 1) != 0 ? '[' : '(';
        table += ",B,1,N,0,0,1,x\n";
    }
    const std::string text = convert(table).text;
    expectLinked(text);
    EXPECT_NE(text.find("\nSet65536=General MIDI Level 2 " + std::string(16, '(') + ":B (65536)\n"), std::string::npos);
}

TEST(PatchTable, ManyFields) {
    const std::string commas(3000, ',');
    EXPECT_EQ(messageOf([&] { convert("a,b,1,N,0,0,1,x\n" + commas + "y\n"); }), "line 2: 3001 fields instead of 8");
    EXPECT_EQ(convert("Type,Bank,Name,MSB,LSB,PC" + commas + "\na,b,N,0,0,1" + commas + "\n").summary.rows, 1);
    const std::string message = messageOf([] { convert("a,b,1,N,0,x" + std::string(57, '-') + "\xC3\xA4" + std::string(5000, 'x') + ",1,x\n"); });
    EXPECT_EQ(message, "line 1: LSB is \"x" + std::string(57, '-') + "\xC3\xA4...\", but it has to be a whole number from 0 to 127");
}

TEST(PatchTable, Prefix) {
    EXPECT_NE(convert(demoTable(), false, "My [new] set").text.find("Set1=My (new) set Keys:Room\n"), std::string::npos);
    EXPECT_NE(convert(demoTable(), false, "").text.find("Set1=Keys:Room\n"), std::string::npos);
}

TEST(PatchTable, WithoutPatches) {
    EXPECT_EQ(convert(kHead).text, "\n[List of Patch Sets]\nNumSets=0\n");
    EXPECT_EQ(convert("\n\n").text, "\n[List of Patch Sets]\nNumSets=0\n");
}
