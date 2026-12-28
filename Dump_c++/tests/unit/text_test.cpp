#include "text.h"

#include <gtest/gtest.h>

#include "json_reader.h"

namespace abidump {
namespace {

using namespace std::string_literals;

TEST(Text, NumbersInBothForms) {
    EXPECT_EQ(hex(0), "0x0");
    EXPECT_EQ(hex(0x1f40), "0x1f40");
    EXPECT_EQ(hex(UINT64_MAX), "0xffffffffffffffff");
    EXPECT_EQ(wide_hex(0), "0x0000000000000000");
    EXPECT_EQ(wide_hex(0x1f40), "0x0000000000001F40");
    EXPECT_EQ(wide_hex(UINT64_MAX), "0xFFFFFFFFFFFFFFFF");
}

TEST(Text, SingularAndPlural) {
    EXPECT_EQ(counted(0, "row", "rows"), "0 rows");
    EXPECT_EQ(counted(1, "row", "rows"), "1 row");
    EXPECT_EQ(counted(2, "row", "rows"), "2 rows");
}

TEST(Text, ControlCharactersCannotReachATerminal) {
    EXPECT_EQ(printable("plain ~ text"), "plain ~ text");
    EXPECT_EQ(printable("a\x1b[31mred"), "a\\x1b[31mred");
    EXPECT_EQ(printable("\n\t\r\x7f"), "\\x0a\\x09\\x0d\\x7f");
    EXPECT_EQ(printable("a\0b"s), "a\\x00b");
    EXPECT_EQ(printable("\xc2\x9b" "31m"), "\\xc2\\x9b31m") << "U+009B begins a command on some terminals";
}

TEST(Text, Utf8StaysAndOtherBytesAreShown) {
    EXPECT_EQ(printable("Gr\xc3\xb6\xc3\x9f" "e \xe2\x82\xac \xf0\x9f\x98\x80"), "Gr\xc3\xb6\xc3\x9f" "e \xe2\x82\xac \xf0\x9f\x98\x80");
    EXPECT_EQ(printable("\xff\xfe"), "\\xff\\xfe");
    EXPECT_EQ(printable("\xc3"), "\\xc3") << "a sequence that is cut off";
    EXPECT_EQ(printable("\xc0\xaf"), "\\xc0\\xaf") << "a detour for a slash";
    EXPECT_EQ(printable("\xed\xa0\x80"), "\\xed\\xa0\\x80") << "a surrogate";
    EXPECT_EQ(printable("\xf4\x90\x80\x80"), "\\xf4\\x90\\x80\\x80") << "above U+10FFFF";
}

TEST(Text, Utf8SequenceAtEveryBorder) {
    const struct {
        char32_t code;
        std::string bytes;
    } cases[] = {{0x7f, "\x7f"},           {0x80, "\xc2\x80"},         {0x7ff, "\xdf\xbf"},           {0x800, "\xe0\xa0\x80"},
                 {0xd7ff, "\xed\x9f\xbf"}, {0xe000, "\xee\x80\x80"},   {0xffff, "\xef\xbf\xbf"},      {0x10000, "\xf0\x90\x80\x80"},
                 {0x10ffff, "\xf4\x8f\xbf\xbf"}};
    for (const auto& c : cases) {
        char32_t code = 0;
        EXPECT_EQ(utf8_sequence(c.bytes, code), c.bytes.size());
        EXPECT_EQ(code, c.code);
        for (std::size_t length = 0; length < c.bytes.size(); ++length) {
            EXPECT_EQ(utf8_sequence(std::string_view(c.bytes).substr(0, length), code), 0u);
        }
    }
}

TEST(Text, EveryByteGivesValidJson) {
    std::string all;
    for (int i = 0; i < 256; ++i) all += static_cast<char>(i);
    const std::string value = test::Json::parse(json_string(all)).text;
    EXPECT_EQ(value.substr(0, 128), all.substr(0, 128));
    EXPECT_EQ(value.substr(128, 8), "\\x80\\x81");
    EXPECT_EQ(test::Json::parse(json_string("\"\\/\b\f\n\r\t")).text, "\"\\/\b\f\n\r\t");
    EXPECT_EQ(test::Json::parse(json_string("\xc3\xb6")).text, "\xc3\xb6");
}

TEST(Text, BeginningsAndEnds) {
    EXPECT_TRUE(starts_with("_ZTV3Car", "_ZTV"));
    EXPECT_FALSE(starts_with("_ZT", "_ZTV"));
    EXPECT_TRUE(ends_with("D1Ev", "Ev"));
    EXPECT_FALSE(ends_with("v", "Ev"));
    EXPECT_TRUE(starts_with("", ""));
}

}  // namespace
}  // namespace abidump
