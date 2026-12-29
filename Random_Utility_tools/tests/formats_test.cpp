#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <sstream>

#include <gtest/gtest.h>

#include "formats/banks.hpp"
#include "formats/music.hpp"
#include "formats/opl_files.hpp"
#include "model/demo.hpp"
#include "model/text.hpp"
#include "raw_bank.hpp"

using namespace fm;

namespace {

std::string hex(const std::string& data) {
    std::string text;
    char part[4];
    for (const char c : data) {
        std::snprintf(part, sizeof part, "%02x", static_cast<unsigned char>(c));
        text += part;
    }
    return text;
}

std::string unhex(const std::string& text) {
    std::string data;
    std::string digits;
    for (const char c : text)
        if (c != ' ') digits += c;
    for (std::size_t i = 0; i < digits.size(); i += 2) data += static_cast<char>(std::stoi(digits.substr(i, 2), nullptr, 16));
    return data;
}

Bank bank(const raw::File& file) {
    Report report;
    return readBnk(file.bytes(), report);
}

std::vector<std::string> warningsOf(const std::function<void(Report&)>& work) {
    Report report;
    work(report);
    return report.warnings();
}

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

const std::vector<MusicTarget> kTargets = {MusicTarget::VgmckOpl2, MusicTarget::VgmckOpl3, MusicTarget::SionOpl, MusicTarget::SionOpn,
                                           MusicTarget::SionOpm,   MusicTarget::SionOpx,   MusicTarget::SionMa3};

struct Definition {
    std::string command; // "@x", "#OPL@", ...
    int number = -1;
    std::string name;
    std::vector<int> values;
};

// Small readers for the music texts
std::vector<Definition> readMusic(const std::string& text, int mode) {
    std::vector<Definition> result;
    std::istringstream lines(text);
    std::string line;
    const std::string commands[] = {"", "@x", "@x", "#OPL@", "#OPN@", "#OPM@", "#OPX@", "#MA@"};
    const std::string command = commands[mode];
    const std::string comment = mode <= 2 ? "; " : "// ";
    while (std::getline(lines, line)) {
        if (line.compare(0, command.size(), command) != 0 || line.find('{') == std::string::npos) continue;
        Definition definition;
        definition.command = command;
        const std::size_t brace = line.find('{');
        definition.number = std::stoi(line.substr(command.size()));
        std::string rest = line.substr(brace + 1);
        if (rest.find(comment) != std::string::npos) {
            definition.name = rest.substr(rest.find(comment) + comment.size());
            rest.resize(rest.find(comment));
        }
        std::string body = rest;
        while (std::getline(lines, line) && line != (mode <= 2 ? "}" : "};")) body += " " + line;
        std::istringstream words(body);
        std::string word;
        while (words >> word) {
            if (mode <= 2) {
                EXPECT_EQ(word.size(), 3u) << word;
                EXPECT_EQ(word[0], '$') << word;
                definition.values.push_back(std::stoi(word.substr(1), nullptr, 16));
            } else {
                definition.values.push_back(std::stoi(word));
            }
        }
        result.push_back(definition);
    }
    return result;
}

} // namespace

// ---- The example, byte by byte ----

class Example : public ::testing::TestWithParam<bool> {
protected:
    // The same instrument from both kinds of bank
    static Bank source() {
        Report report;
        if (!GetParam()) return bank([] {
            raw::File file;
            file.records = {raw::demo()};
            file.names = {{0, 1, "DEMO"}};
            return file;
        }());
        std::string ibk = "IBK\x1A" + unhex("a1 01 10 00 f2 f2 37 37 02 00 0a 00 00 00 00 00") + std::string(127 * 16, '\0');
        ibk += "DEMO" + std::string(5, '\0') + std::string(127 * 9, '\0');
        Bank all = readIbk(ibk, report);
        EXPECT_EQ(all.instruments.size(), 128u);
        all.instruments.resize(1);
        return all;
    }
    static std::string music(int mode) {
        Report report;
        return writeMusic(source(), kTargets[static_cast<std::size_t>(mode - 1)], "demo.bnk", 0, report);
    }
};

TEST_P(Example, Vgmck) {
    EXPECT_EQ(music(1), "#TITLE-E Patches from demo.bnk\n#EX-OPL2 ABCDEFGHI\n\n"
                        "@x0 = { ; DEMO\n  $A1 $01 $10 $00 $F2\n  $F2 $37 $37 $02 $00\n  $0A\n}\n");
    EXPECT_EQ(music(2), "#TITLE-E Patches from demo.bnk\n#EX-OPL3 ABCDEFGHIJKLMNOPQR\n\n"
                        "@x0 = { ; DEMO\n  $A1 $10 $F2 $37 $02\n  $01 $00 $F2 $37 $00\n  $05\n}\n");
}

TEST_P(Example, Sion) {
    const std::string title = "#TITLE{Patches from demo.bnk};\n\n";
    EXPECT_EQ(music(3), title + "#OPL@0{0 5 // DEMO\n  02 15 02 07 01 03 16 00 00 01 01\n  00 15 02 07 00 03 00 00 00 01 00\n};\n");
    EXPECT_EQ(music(4), title + "#OPN@0{0 5 // DEMO\n  31 04 00 07 03 16 00 01 00 01\n  31 04 14 07 03 00 00 01 00 00\n};\n");
    EXPECT_EQ(music(5), title + "#OPM@0{0 5 // DEMO\n  31 04 00 07 03 16 00 01 00 00 01\n  31 04 14 07 03 00 00 01 00 00 00\n};\n");
    EXPECT_EQ(music(6), title + "#OPX@0{0 5 // DEMO\n  02 31 04 00 07 03 16 00 01 00 00 01\n  00 31 04 14 07 03 00 00 01 00 00 00\n};\n");
    EXPECT_EQ(music(7), title + "#MA@0{0 5 // DEMO\n  02 15 02 00 07 03 16 00 00 01 00 01\n  00 15 02 07 07 03 00 00 00 01 00 00\n};\n");
}

TEST_P(Example, BinaryFiles) {
    Report report;
    EXPECT_EQ(hex(writeOp3(source(), report)), "a110f237020100f23700000000000000000000000000"
                                               "10003a000200");
    EXPECT_EQ(hex(writeSbi(source().instruments[0], report)), "5342491a44454d4f" + std::string(56, '0') + "a1011000f2f2373702000a" + std::string(10, '0'));
    EXPECT_TRUE(report.warnings().empty());
}

TEST_P(Example, CHeader) {
    Report report;
    const std::string text = writeOplHeader(source(), "demo.bnk", 0, report);
    EXPECT_EQ(text.find("/* Patches from demo.bnk */\n\n"), 0u);
    EXPECT_NE(text.find("BYTE BCODE gbPercMap[128][2] =\n{\n    {  0,  0}, {  1,  0},"), std::string::npos);
    EXPECT_NE(text.find("patchStruct glpPatch[] =\n{\n    /* 0 DEMO */\n"
                        "    { 0xa1, 0x10, 0xf2, 0x37, 0x02, 0x01, 0x00, 0xf2, 0x37, 0x00, 0x00, 0x00, 0x00, 0x00,\n"
                        "      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x3a, 0x00, 0x02, 0x00 }\n};\n"),
              std::string::npos)
        << text;
}

INSTANTIATE_TEST_SUITE_P(FromBnkAndIbk, Example, ::testing::Bool());

// ---- Field by field ----

namespace {

void expectEverything(const std::vector<raw::Record>& records, const Bank& got, const std::string& what) {
    Report report;
    ASSERT_EQ(got.instruments.size(), records.size()) << what;
    std::string op3;
    for (const raw::Record& record : records) op3 += raw::op3(record);
    ASSERT_EQ(hex(writeOp3(got, report)), hex(op3)) << what;
    for (std::size_t i = 0; i < records.size(); ++i)
        ASSERT_EQ(hex(writeSbi(got.instruments[i], report)), hex(raw::sbi(records[i], got.instruments[i].rawName))) << what << " " << i;
    for (std::size_t start = 0; start < records.size(); start += 256) {
        Bank part;
        const std::size_t end = std::min(records.size(), start + 256);
        part.instruments.assign(got.instruments.begin() + static_cast<std::ptrdiff_t>(start), got.instruments.begin() + static_cast<std::ptrdiff_t>(end));
        for (int mode = 1; mode <= 7; ++mode) {
            const std::vector<Definition> definitions = readMusic(writeMusic(part, kTargets[static_cast<std::size_t>(mode - 1)], "x", 0, report), mode);
            ASSERT_EQ(definitions.size(), end - start) << what;
            for (std::size_t i = 0; i < definitions.size(); ++i) {
                EXPECT_EQ(definitions[i].number, static_cast<int>(i));
                EXPECT_EQ(definitions[i].name, got.instruments[start + i].name);
                ASSERT_EQ(definitions[i].values, raw::music(records[start + i], mode)) << what << ", record " << start + i << ", mode " << mode;
            }
        }
    }
}

} // namespace

TEST(Fields, EveryValueOfEveryByteOfABnkRecord) {
    for (std::size_t place = 0; place < 30; ++place) {
        std::vector<raw::Record> records(256);
        for (unsigned value = 0; value < 256; ++value) records[value].bytes[place] = static_cast<raw::Byte>(value);
        expectEverything(records, bank(raw::plainFile(records)), "byte " + std::to_string(place));
    }
}

TEST(Fields, EveryValueOfEveryByteOfAnIbkRecord) {
    // The place of each byte of .IBK in the 28 bytes of .OP3
    const std::size_t places[11] = {0, 5, 1, 6, 2, 7, 3, 8, 4, 9, 24};
    for (std::size_t place = 0; place < 16; ++place)
        for (int half = 0; half < 2; ++half) {
            std::string ibk = "IBK\x1A";
            for (int value = 0; value < 128; ++value) {
                std::string record(16, '\0');
                record[place] = static_cast<char>(half * 128 + value);
                ibk += record;
            }
            ibk += std::string(128 * 9, '\0');
            Report report;
            const Bank got = readIbk(ibk, report);
            const std::string op3 = writeOp3(got, report);
            for (int i = 0; i < 128; ++i) {
                const int value = half * 128 + i;
                std::string expected(28, '\0');
                expected[22] = 0x10, expected[24] = 0x30, expected[26] = 2;
                if (place == 8 || place == 9) expected[places[place]] = static_cast<char>(value % 8);
                else if (place == 10) expected[24] = static_cast<char>(0x30 + value % 16);
                else if (place < 8) expected[places[place]] = static_cast<char>(value);
                ASSERT_EQ(hex(op3.substr(static_cast<std::size_t>(i) * 28, 28)), hex(expected)) << "byte " << place << ", value " << value;

                std::string sbi = "SBI\x1A" + std::string(48, '\0');
                if (place < 10) sbi[36 + place] = static_cast<char>(place >= 8 ? value % 8 : value);
                if (place == 10) sbi[46] = static_cast<char>(value % 16);
                if (place == 11) sbi[47] = static_cast<char>(value);
                ASSERT_EQ(hex(writeSbi(got.instruments[static_cast<std::size_t>(i)], report)), hex(sbi)) << "byte " << place << ", value " << value;
            }
        }
}

TEST(Fields, PercussionOfAnIbkRecordIsKeptInSbi) {
    std::string ibk = "IBK\x1A" + unhex("00 00 00 00 00 00 00 00 00 00 00 07 f4 26 99 98") + std::string(127 * 16 + 128 * 9, '\0');
    Report report;
    const Instrument snare = readIbk(ibk, report).instruments[0];
    EXPECT_TRUE(snare.percussive);
    EXPECT_EQ(snare.transposition, -12);
    EXPECT_EQ(snare.fixedNote, 0x26);
    EXPECT_EQ(hex(writeSbi(snare, report).substr(47)), "07f4260000");
    EXPECT_TRUE(report.warnings().empty());
}

TEST(Fields, RandomInstrumentsAreReadBack) {
    std::mt19937 random(20240501);
    for (int round = 0; round < 20; ++round) {
        std::vector<raw::Record> records(256);
        for (raw::Record& record : records) record = raw::randomRecord(random, round % 2 == 0);
        expectEverything(records, bank(raw::plainFile(records)), "round " + std::to_string(round));
    }
}

TEST(Fields, WrittenBanksAreReadBack) {
    std::mt19937 random(5);
    std::vector<raw::Record> records(300);
    for (raw::Record& record : records) record = raw::randomRecord(random, true);
    raw::File file = raw::plainFile(records);
    file.names[17].flag = 0;
    const Bank first = bank(file);
    Report report;
    const Bank second = readBnk(writeBnk(first), report);
    EXPECT_TRUE(report.warnings().empty());
    EXPECT_TRUE(report.hints().empty());
    expectEverything(records, second, "written bank");
    for (std::size_t i = 0; i < records.size(); ++i) {
        EXPECT_EQ(second.instruments[i].name, first.instruments[i].name);
        EXPECT_EQ(second.instruments[i].used, i != 17);
    }

    Bank half = first;
    half.instruments.resize(128);
    const std::string ibk = writeIbk(half);
    EXPECT_EQ(ibk.size(), 3204u);
    records.resize(128);
    expectEverything(records, readIbk(ibk, report), "written .IBK");
    EXPECT_THROW(writeIbk(first), FormatError);
}

// ---- The structure of a bank ----

namespace {

// Record i has the level i % 64 and the feedback i / 64 % 8, so that each one can be recognised.
std::vector<raw::Record> numbered(std::size_t count) {
    std::vector<raw::Record> records(count);
    for (std::size_t i = 0; i < count; ++i) {
        records[i].at(0, raw::Level) = static_cast<raw::Byte>(i % 64);
        records[i].at(0, raw::Feedback) = static_cast<raw::Byte>(i / 64 % 8);
        records[i].at(1, raw::Level) = static_cast<raw::Byte>(i / 512 % 64);
        records[i].at(1, raw::Attack) = static_cast<raw::Byte>(i / 32768);
    }
    return records;
}

} // namespace

TEST(BankStructure, NamesBelongToTheRecordTheyPointTo) {
    raw::File file;
    file.records = numbered(4);
    file.names = {{2, 1, "ALTO"}, {0, 1, "BASS"}, {3, 1, "CELLO"}, {1, 1, "DRUM"}};
    for (const bool behind : {false, true})
        for (const std::size_t gap : {0u, 1u, 100u}) {
            file.namesBehind = behind;
            file.gap = gap;
            const Bank got = bank(file);
            ASSERT_EQ(got.instruments.size(), 4u);
            const char* const names[] = {"BASS", "DRUM", "ALTO", "CELLO"};
            for (std::size_t i = 0; i < 4; ++i) {
                EXPECT_EQ(got.instruments[i].name, names[i]);
                EXPECT_EQ(got.instruments[i].number, static_cast<int>(i));
                EXPECT_EQ(got.instruments[i].modulator.totalLevel, i);
                EXPECT_TRUE(got.instruments[i].used);
            }
        }
}

TEST(BankStructure, FreeRecords) {
    raw::File file;
    file.records = numbered(5);
    // Free entries point to record 0, which is in use.
    file.names = {{0, 0, ""}, {1, 1, "ONE"}, {0, 0, ""}, {0, 1, "ZERO"}, {4, 0, "OLD"}};
    Report report;
    const Bank got = readBnk(file.bytes(), report);
    const bool used[] = {true, true, false, false, false};
    for (std::size_t i = 0; i < 5; ++i) EXPECT_EQ(got.instruments[i].used, used[i]) << i;
    EXPECT_EQ(got.instruments[0].name, "ZERO");
    EXPECT_EQ(got.instruments[1].name, "ONE");
    EXPECT_EQ(got.instruments[2].name, "");
    EXPECT_EQ(got.instruments[4].name, "OLD");
    EXPECT_TRUE(report.warnings().empty());
}

TEST(BankStructure, DifferentSizes) {
    for (const std::size_t count : {0u, 1u, 255u, 256u, 257u, 1024u, 1025u, 65535u}) {
        raw::File file = raw::plainFile(numbered(count));
        std::reverse(file.names.begin(), file.names.end());
        const std::string data = file.bytes();
        const auto start = std::chrono::steady_clock::now();
        Report report;
        const Bank got = readBnk(data, report);
        const std::string op3 = writeOp3(got, report);
        EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(2));
        ASSERT_EQ(got.instruments.size(), count);
        std::string expected;
        for (std::size_t i = 0; i < count; ++i) {
            ASSERT_EQ(got.instruments[i].name, "I" + std::to_string(i));
            expected += raw::op3(file.records[i]);
        }
        EXPECT_TRUE(op3 == expected) << count;
        EXPECT_TRUE(report.warnings().empty());
    }
}

TEST(BankStructure, TheVariantWithVersionZeroUsesAllRecords) {
    raw::File file = raw::plainFile(numbered(128));
    file.major = 0;
    for (std::size_t i = 0; i < 128; ++i) file.names[i].flag = i % 3 == 0 ? 0 : static_cast<unsigned>(i);
    Report report;
    const Bank got = readBnk(file.bytes(), report);
    EXPECT_TRUE(std::all_of(got.instruments.begin(), got.instruments.end(), [](const Instrument& one) { return one.used; }));
    EXPECT_EQ(got.instruments[3].name, "I3");
    ASSERT_EQ(report.hints().size(), 1u);
    EXPECT_NE(report.hints()[0].find("version 0.0"), std::string::npos);
    EXPECT_TRUE(report.warnings().empty());
}

TEST(BankStructure, TwoNamesForOneRecord) {
    raw::File file;
    file.records = numbered(2);
    file.names = {{1, 1, "FIRST"}, {1, 1, "SECOND"}};
    Report report;
    const Bank got = readBnk(file.bytes(), report);
    EXPECT_EQ(got.instruments[1].name, "FIRST");
    EXPECT_FALSE(got.instruments[0].used);
    EXPECT_TRUE(contains(report.warnings(), "1 name belongs to a record that has a name already, beginning with record 1"));
}

TEST(BankStructure, Names) {
    raw::File file;
    file.records = numbered(6);
    file.names = {{0, 1, "EIGHTLET"}, {1, 1, "NINELETTR"}, {2, 1, "TWO  "}, {3, 1, ""}, {4, 1, "\x9A\x81\xE1\x01\x7F"}, {5, 1, std::string("AB\0CD", 5)}};
    const Bank got = bank(file);
    EXPECT_EQ(got.instruments[0].name, "EIGHTLET");
    EXPECT_EQ(got.instruments[1].name, "NINELETTR");
    EXPECT_EQ(got.instruments[2].name, "TWO");
    EXPECT_EQ(got.instruments[3].name, "");
    EXPECT_EQ(got.instruments[4].name, "\xC3\x9C\xC3\xBC\xC3\x9F\xE2\x98\xBA\xE2\x8C\x82"); // U umlaut, u umlaut, sharp s, a face, a house
    EXPECT_EQ(got.instruments[5].name, "AB");
}

TEST(BankStructure, ValuesAboveTheirRangeAreCutAndReported) {
    std::vector<raw::Record> records(4);
    records[1].at(0, raw::Attack) = 0xF3;
    records[2].at(1, raw::Feedback) = 0xFF; // has no meaning there
    records[3].at(0, raw::Level) = 64;
    Report ignored;
    const Bank got = readBnk(raw::plainFile(records).bytes(), ignored);
    EXPECT_EQ(got.instruments[1].modulator.attack, 3);
    EXPECT_EQ(got.instruments[3].modulator.totalLevel, 0);
    // The instruments that are written count, not everything in the file.
    const std::vector<std::string> both = {"2 instruments have values above their range; only the bits that belong to them are used (1 \"I1\", 3 \"I3\")"};
    EXPECT_TRUE(ignored.warnings().empty());
    EXPECT_EQ(warningsOf([&](Report& report) { writeOp3(got, report); }), both);
    EXPECT_EQ(warningsOf([&](Report& report) { writeOplHeader(got, "x", 0, report); }), both);
    for (const MusicTargetName& target : musicTargets())
        EXPECT_EQ(warningsOf([&](Report& report) { writeMusic(got, target.target, "x", 0, report); }), both) << target.word;
    EXPECT_EQ(warningsOf([&](Report& report) { for (const Instrument& one : got.instruments) writeSbi(one, report); }), both);
    EXPECT_TRUE(warningsOf([&](Report& report) { writeSbi(got.instruments[2], report); }).empty());

    std::string ibk = "IBK\x1A" + std::string(3200, '\0');
    ibk[4 + 2 * 16 + 9] = 8; // register 0xE0 of the carrier
    ibk[4 + 3 * 16 + 8] = 7;
    const Bank creative = readIbk(ibk, ignored);
    EXPECT_EQ(warningsOf([&](Report& report) { writeOp3(creative, report); }),
              std::vector<std::string>{"1 instrument has values above their range; only the bits that belong to them are used (2)"});
}

TEST(BankStructure, ErrorsNameThePlace) {
    const raw::File file = raw::plainFile(numbered(3));
    const std::string good = file.bytes();
    const auto with = [&](std::size_t offset, unsigned long long value, int bytes) {
        std::string number;
        raw::number(number, value, bytes);
        std::string data = good;
        data.replace(offset, number.size(), number);
        return messageOf([&] {
            Report report;
            readBnk(data, report);
        });
    };
    EXPECT_EQ(with(2, 'a', 1), "this is no AdLib bank: \"ADLIB-\" is missing at offset 0x2");
    EXPECT_EQ(with(10, 4, 2), "4 instruments from offset 0x40 on need a file of 184 bytes, but it has only 154");
    EXPECT_EQ(with(12, 5, 4), "the names begin at offset 0x5, inside of the header");
    EXPECT_EQ(with(16, 0xFFFFFFFF, 4), "3 instruments from offset 0xFFFFFFFF on need a file of 4294967385 bytes, but it has only 154");
    const std::string single = raw::plainFile(numbered(1)).bytes();
    EXPECT_EQ(messageOf([&] {
                  Report report;
                  readBnk(single.substr(0, single.size() - 1), report);
              }),
              "1 instrument from offset 0x28 on needs a file of 70 bytes, but it has only 69");
    EXPECT_EQ(with(16, 30, 4), "the names at offset 0x1C and the instruments at offset 0x1E overlap");
    EXPECT_EQ(with(28, 3, 2), "name 0 belongs to record 3, but there are only 3 records");
    EXPECT_EQ(with(8, 4, 2), "the header announces 4 records in use, but there are only 3");
    EXPECT_EQ(with(8, 2, 2), "");
}

TEST(BankStructure, IbkOfTheWrongSize) {
    std::string ibk = "IBK\x1A" + std::string(3200, '\0');
    Report report;
    EXPECT_EQ(readIbk(ibk, report).instruments.size(), 128u);
    EXPECT_TRUE(report.warnings().empty());
    readIbk(ibk + "abc", report);
    EXPECT_TRUE(contains(report.warnings(), "3 bytes behind the end of the bank are ignored"));
    readIbk(ibk + "a", report);
    EXPECT_TRUE(contains(report.warnings(), "1 byte behind the end of the bank is ignored"));
    EXPECT_EQ(messageOf([&] { readIbk(ibk.substr(1), report); }), "this is no Creative bank: \"IBK\" and 0x1A are missing at the beginning");
    EXPECT_EQ(messageOf([&] { readIbk(ibk.substr(0, 3203), report); }), "a Creative bank has 3204 bytes, but the file has only 3203");
}

// ---- What is lost ----

namespace {

std::vector<std::string> musicWarnings(const std::function<void(raw::Record&)>& change, int mode) {
    std::vector<raw::Record> records(3);
    change(records[1]);
    const Bank source = bank(raw::plainFile(records));
    return warningsOf([&](Report& report) { writeMusic(source, kTargets[static_cast<std::size_t>(mode - 1)], "x", 0, report); });
}

} // namespace

TEST(Losses, AreReportedForTheTargetsThatHaveThem) {
    struct Case {
        std::function<void(raw::Record&)> change;
        std::string message;
        std::vector<int> modes;
    };
    const std::vector<Case> cases = {
        {[](raw::Record& r) { r.wave(0) = 1; }, "1 instrument uses waveforms that ", {4, 5}},
        {[](raw::Record& r) { r.wave(1) = 5; }, "1 instrument uses waveforms ", {1, 4, 5}},
        {[](raw::Record& r) { r.at(1, raw::Ksl) = 2; }, "1 instrument gets quieter with higher notes (KSL)", {4, 5, 6}},
        {[](raw::Record& r) { r.at(0, raw::Vibrato) = 1; }, "1 instrument uses vibrato", {3, 4, 5, 6, 7}},
        {[](raw::Record& r) { r.percussive() = 1, r.voice() = 9; }, "(1 \"I1\" cymbal)", {1, 2, 3, 4, 5, 6, 7}},
        {[](raw::Record& r) { r.percussive() = 1, r.voice() = 6; }, "never", {}},
        {[](raw::Record& r) { r.at(0, raw::Tremolo) = r.at(0, raw::Ksr) = 1; }, "never", {}},
    };
    for (const Case& each : cases)
        for (int mode = 1; mode <= 7; ++mode) {
            const std::vector<std::string> warnings = musicWarnings(each.change, mode);
            const bool expected = std::find(each.modes.begin(), each.modes.end(), mode) != each.modes.end();
            EXPECT_EQ(warnings.size(), expected ? 1u : 0u) << each.message << " " << mode;
            EXPECT_EQ(contains(warnings, each.message), expected) << each.message << " " << mode;
        }
}

TEST(Losses, AreCountedOncePerInstrument) {
    std::vector<raw::Record> records(12);
    for (raw::Record& record : records) record.wave(0) = record.wave(1) = 1;
    const Bank source = bank(raw::plainFile(records));
    EXPECT_EQ(warningsOf([&](Report& report) { writeMusic(source, MusicTarget::SionOpn, "x", 0, report); }),
              std::vector<std::string>{"12 instruments use waveforms that OPN does not have; sine is used (0 \"I0\", 1 \"I1\", 2 \"I2\", ...)"});
}

TEST(Losses, TranspositionAndFixedNoteOfAnIbk) {
    const std::string ibk = "IBK\x1A" + unhex("00 00 00 00 00 00 00 00 00 00 00 06 05 26 00 00 00 00 00 00 00 00 00 00 00 00 00 00 05 26 00 00") +
                            std::string(126 * 16 + 128 * 9, '\0');
    Report ignored;
    const Bank source = readIbk(ibk, ignored);
    const std::vector<std::string> both = {"2 instruments have a transposition, which is lost (0, 1)", "1 instrument has a fixed note, which is lost (0)"};
    EXPECT_EQ(warningsOf([&](Report& report) { writeMusic(source, MusicTarget::VgmckOpl3, "x", 0, report); }), both);
    EXPECT_EQ(warningsOf([&](Report& report) { writeOp3(source, report); }), both);
    EXPECT_EQ(warningsOf([&](Report& report) { writeOplHeader(source, "x", 0, report); }), std::vector<std::string>{both[0]});
    EXPECT_EQ(warningsOf([&](Report& report) { writeSbi(source.instruments[0], report); }), std::vector<std::string>{});
    EXPECT_EQ(warningsOf([&](Report& report) { writeSbi(source.instruments[1], report); }),
              std::vector<std::string>{"1 instrument has a transposition, which is lost (1)"});
}

TEST(Losses, SbiWithAStrangeVoice) {
    raw::Record record;
    record.percussive() = 1;
    record.voice() = 3;
    const Bank source = bank(raw::plainFile({record}));
    Report report;
    EXPECT_EQ(writeSbi(source.instruments[0], report)[47], 3);
    EXPECT_TRUE(contains(report.warnings(), "is percussive with a voice other than 6 to 10"));
}

// ---- Texts ----

TEST(Texts, NumbersEndWith255) {
    Report report;
    const Bank full = bank(raw::plainFile(numbered(256)));
    for (int mode = 1; mode <= 7; ++mode) {
        const std::vector<Definition> all = readMusic(writeMusic(full, kTargets[static_cast<std::size_t>(mode - 1)], "x", 0, report), mode);
        EXPECT_EQ(all.back().number, 255);
    }
    EXPECT_THROW(writeMusic(full, MusicTarget::SionOpl, "x", 1, report), FormatError);
    Bank one;
    one.instruments = {full.instruments[3]};
    EXPECT_EQ(readMusic(writeMusic(one, MusicTarget::SionOpl, "x", 255, report), 3).at(0).number, 255);
}

TEST(Texts, ANameCannotEndADefinitionOrAComment) {
    raw::File file = raw::plainFile(numbered(3));
    file.names[0].name = "a};b{";
    file.names[1].name = "*/x/*";
    file.names[2].name = "l\nne\r";
    const Bank source = bank(file);
    Report report;
    for (int mode = 1; mode <= 7; ++mode) {
        const std::string text = writeMusic(source, kTargets[static_cast<std::size_t>(mode - 1)], "};\nx", 0, report);
        EXPECT_EQ(std::count(text.begin(), text.end(), '}'), mode <= 2 ? 3 : 4) << text;
        EXPECT_EQ(std::count(text.begin(), text.end(), '{'), mode <= 2 ? 3 : 4) << text;
        const std::vector<Definition> all = readMusic(text, mode);
        ASSERT_EQ(all.size(), 3u);
        EXPECT_EQ(all[0].name, "a__b_");
        EXPECT_EQ(all[2].values, raw::music(file.records[2], mode));
    }
    const std::string header = writeOplHeader(source, "a*/b/*\nc", 0, report);
    EXPECT_EQ(header.compare(0, 32, "/* Patches from a_/b/__c */\n\n/* "), 0) << header.substr(0, 40);
    EXPECT_NE(header.find("/* 1 _/x/_ */"), std::string::npos);
}

TEST(Texts, ADefinitionWithoutANameHasNoComment) {
    raw::File file = raw::plainFile(numbered(1));
    file.names[0].name = "";
    Report report;
    EXPECT_NE(writeMusic(bank(file), MusicTarget::VgmckOpl2, "x", 7, report).find("@x7 = {\n"), std::string::npos);
    EXPECT_NE(writeMusic(bank(file), MusicTarget::SionOpm, "x", 7, report).find("#OPM@7{1 0\n"), std::string::npos);
    EXPECT_NE(writeOplHeader(bank(file), "x", 0, report).find("/* 0 */"), std::string::npos);
}

TEST(Texts, TheHeaderNeedsAnInstrument) {
    Report report;
    EXPECT_THROW(writeOplHeader(Bank(), "x", 0, report), FormatError);
    EXPECT_EQ(writeOp3(Bank(), report), "");
    EXPECT_EQ(writeMusic(Bank(), MusicTarget::SionOpl, "x", 0, report), "#TITLE{Patches from x};\n");
}

TEST(Texts, CodePage437) {
    std::string all;
    for (int i = 0; i < 256; ++i) all += static_cast<char>(i);
    const std::string text = fromCodePage437(all);
    EXPECT_EQ(findInvalidUtf8(text), std::string::npos);
    EXPECT_EQ(text.find('\n'), std::string::npos);
    EXPECT_NE(text.find(" !\"#$%&'()*+,-./0123456789:;<=>?@ABC"), std::string::npos);
    EXPECT_EQ(fromCodePage437("\x80\x84\x94\xE1\xFE"), "\xC3\x87\xC3\xA4\xC3\xB6\xC3\x9F\xE2\x96\xA0");
}

TEST(Texts, InvalidUtf8IsFound) {
    for (const char* good : {"", "abc", "\xC3\xA4", "\xE2\x82\xAC", "\xF0\x9F\x8E\xB9", "\xED\x9F\xBF", "\xF4\x8F\xBF\xBF"})
        EXPECT_EQ(findInvalidUtf8(good), std::string::npos) << good;
    for (const char* bad : {"\x80", "\xC3", "\xC0\x80", "\xC1\xBF", "\xE0\x80\x80", "\xED\xA0\x80", "\xF0\x80\x80\x80", "\xF4\x90\x80\x80", "\xF5\x80\x80\x80", "\xFF"})
        EXPECT_EQ(findInvalidUtf8(std::string("ab") + bad), 2u) << hex(bad);
    EXPECT_EQ(asValidUtf8("a\xFF\xC3\xA4\xC3"), "a_\xC3\xA4_");
}

TEST(Texts, Encodings) {
    EXPECT_EQ(toUtf8("\x80\xE4", "windows-1252"), "\xE2\x82\xAC\xC3\xA4");
    EXPECT_EQ(toUtf8("\xE4", "Latin1"), "\xC3\xA4");
    EXPECT_EQ(toUtf8("\x84", "CP437"), "\xC3\xA4");
    EXPECT_EQ(toUtf8(std::string("\xFF\xFE\xE4\0=\xD8\xB9\xDF", 8), "utf-16"), "\xEF\xBB\xBF\xC3\xA4\xF0\x9F\x9E\xB9");
    EXPECT_EQ(toUtf8(std::string("\xFE\xFF\0\xE4", 4), "UTF_16"), "\xEF\xBB\xBF\xC3\xA4");
    EXPECT_EQ(toUtf8(std::string("\0A", 2), "utf-16be"), "A");
    EXPECT_THROW(toUtf8("a", "utf-16le"), InvalidText);
    EXPECT_THROW(toUtf8(std::string("\0\xD8" "A\0", 4), "utf-16le"), InvalidText);
    EXPECT_THROW(toUtf8("\x81", "cp1252"), InvalidText);
    EXPECT_THROW(toUtf8("\x81", "ascii"), InvalidText);
    EXPECT_THROW(toUtf8("a", "no-such-encoding"), UnknownEncoding);
    try {
        toUtf8("one\ntwo\xE4", "utf-8");
        ADD_FAILURE();
    } catch (const InvalidText& error) {
        EXPECT_EQ(error.before, "one\ntwo");
    }
}

TEST(DemoBank, CanBeRead) {
    Report report;
    const Bank got = readBnk(writeBnk(demoBank()), report);
    EXPECT_TRUE(report.warnings().empty());
    ASSERT_EQ(got.instruments.size(), 10u);
    EXPECT_EQ(got.instruments[0].name, "DEMO");
    EXPECT_FALSE(got.instruments[4].used);
    EXPECT_EQ(hex(writeOp3(got, report).substr(0, 28)), hex(raw::op3(raw::demo())));
}
