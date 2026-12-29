#include "core/text.h"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <random>

#include "core/limits.h"
#include "core/model.h"

namespace vitefa {
namespace {

using namespace std::string_literals;

TEST(Names, EnvironmentLimits) {
  EXPECT_EQ(check_environment_name("shop"), "");
  EXPECT_EQ(check_environment_name("a"), "");
  EXPECT_EQ(check_environment_name("Shop-1.live_2"), "");
  EXPECT_EQ(check_environment_name(std::string(127, 'x')), "");
  EXPECT_EQ(check_environment_name(std::string(128, 'x')), "");
  EXPECT_NE(check_environment_name(std::string(129, 'x')), "");
  for (const char* bad : {"", "-a", ".a", "a b", "a/b", "k\xC3\xA9y", "a\n", "..", "a:b"}) EXPECT_NE(check_environment_name(bad), "") << bad;
  EXPECT_NE(check_environment_name("a\0b"s), "");
}

TEST(Names, SettingLimits) {
  EXPECT_EQ(check_setting_name("a"), "");
  EXPECT_EQ(check_setting_name("k\xC3\xA9y with space"), "");
  EXPECT_EQ(check_setting_name("a_%*?=#"), "");
  for (const std::size_t length : {std::size_t{64}, std::size_t{65}, kMaxSettingName - 1, kMaxSettingName}) {
    EXPECT_EQ(check_setting_name(std::string(length, 'n')), "") << length;
  }
  EXPECT_NE(check_setting_name(std::string(kMaxSettingName + 1, 'n')), "");
  for (const char* bad : {"", " a", "a ", " ", "a\nb", "a\tb", "a\x7F", "a\xC2\x9B", "\xFC", "a\xC3"}) {
    EXPECT_NE(check_setting_name(bad), "") << bad;
  }
  EXPECT_NE(check_setting_name("a\0b"s), "");
  EXPECT_EQ(check_setting_name(std::string(253, 'n') + "\xC3\xA9"), "");   // 255 bytes
  EXPECT_NE(check_setting_name(std::string(254, 'n') + "\xC3\xA9"), "");  // 256 bytes
}

TEST(Values, LimitsAndPosition) {
  EXPECT_EQ(check_value_text(""), "");
  EXPECT_EQ(check_value_text(std::string(65535, 'v')), "");
  EXPECT_EQ(check_value_text(std::string(65536, 'v')), "");
  EXPECT_EQ(check_value_text(std::string(kMaxValue - 1, 'v')), "");
  EXPECT_EQ(check_value_text(std::string(kMaxValue, 'v')), "");
  EXPECT_EQ(check_value_text(std::string(kMaxValue + 1, 'v')), "has 1048577 bytes, 1048576 are allowed");
  EXPECT_EQ(check_value_text("ab\xFC"), "is not valid UTF-8, see byte 3");
  EXPECT_EQ(check_value_text("ab\0c"s), "contains the byte 0 as byte 3");
  EXPECT_EQ(check_value_text("a\nb\t\x1B"), "");
}

TEST(Utf8, Borders) {
  for (const char* good : {"\x7F", "\xC2\x80", "\xDF\xBF", "\xE0\xA0\x80", "\xED\x9F\xBF", "\xEE\x80\x80", "\xEF\xBF\xBF",
                           "\xF0\x90\x80\x80", "\xF4\x8F\xBF\xBF"}) {
    EXPECT_FALSE(find_invalid_utf8(good)) << to_hex(good);
    const std::string text(good);
    // Every shortened sequence is wrong at its start.
    for (std::size_t length = 1; length < text.size(); ++length) EXPECT_EQ(find_invalid_utf8("x" + text.substr(0, length)), 1U);
  }
  for (const char* bad : {"\x80", "\xBF", "\xC0\x80", "\xC1\xBF", "\xE0\x9F\xBF", "\xED\xA0\x80", "\xF0\x8F\xBF\xBF", "\xF4\x90\x80\x80",
                          "\xF5\x80\x80\x80", "\xFF", "\xC2\x41", "\xE1\x80\x41"}) {
    EXPECT_EQ(find_invalid_utf8(bad), 0U) << to_hex(bad);
  }
}

TEST(Printable, OneHarmlessLine) {
  EXPECT_EQ(printable("a\nb"), "a\\nb");
  EXPECT_EQ(printable("\t\r\x1B[31m\x7F"), "\\t\\r\\x1b[31m\\x7f");
  EXPECT_EQ(printable("\xC2\x9B" "2J"), "\\x9b2J");
  EXPECT_EQ(printable("caf\xC3\xA9 \xE2\x82\xAC"), "caf\xC3\xA9 \xE2\x82\xAC");
  EXPECT_EQ(printable("a\xFF" "b"), "a\\xffb");
  EXPECT_EQ(printable("a\0b"s), "a\\x00b");
}

TEST(Glob, Matching) {
  const auto yes = [](const char* pattern, const char* text) { EXPECT_TRUE(Glob(pattern).matches(text)) << pattern << " " << text; };
  const auto no = [](const char* pattern, const char* text) { EXPECT_FALSE(Glob(pattern).matches(text)) << pattern << " " << text; };
  yes("*", "");
  yes("*", "abc");
  yes("a*c", "abbbc");
  yes("a*c", "ac");
  yes("*b*", "abc");
  yes("?", "\xC3\xA9");
  yes("a?c", "a\xE2\x82\xAC" "c");
  yes("*aab", "aaaab");
  yes("**a", "bca");
  no("", "a");
  no("a_c", "abc");  // no SQL pattern
  no("a%", "abc");
  yes("a_c", "a_c");
  no("a?c", "ac");
  no("abc", "ABC");
  no("a*b", "abc");
  no("?", "");
  no("?", "ab");
  yes("*?", "\xE2\x82\xAC");
  no("??", "\xE2\x82\xAC");
  yes("?*?", "\xE2\x82\xAC\xC3\xA9");
}

// Follows the meaning of the signs word for word, and may be slow.
bool slow_match(std::string_view pattern, std::string_view text) {
  if (pattern.empty()) return text.empty();
  if (pattern[0] == '*') return slow_match(pattern.substr(1), text) || (!text.empty() && slow_match(pattern, text.substr(1)));
  if (text.empty()) return false;
  if (pattern[0] != '?') return pattern[0] == text[0] && slow_match(pattern.substr(1), text.substr(1));
  if ((text[0] & 0xC0) == 0x80) return false;  // a '*' before took a part of a character
  std::size_t length = 1;
  while (length < text.size() && (text[length] & 0xC0) == 0x80) ++length;
  return slow_match(pattern.substr(1), text.substr(length));
}

TEST(Glob, AgreesWithASimpleSearch) {
  std::mt19937 random(4);
  const std::array<const char*, 6> signs{"a", "b", "\xC3\xA9", "\xE2\x82\xAC", "?", "*"};
  int matches = 0;
  for (int i = 0; i < 20000; ++i) {
    std::string pattern;
    std::string text;
    for (std::uint32_t j = random() % 9; j > 0; --j) pattern += signs[random() % 6];
    for (std::uint32_t j = random() % 9; j > 0; --j) text += signs[random() % 4];
    // The same with a long beginning, so that the words of a set have to work together.
    const std::string before = i % 2 == 0 ? "" : std::string(random() % 600, 'a');
    const bool expected = slow_match(pattern, text);
    ASSERT_EQ(Glob(before + pattern).matches(before + text), expected) << before << pattern << " " << text;
    matches += expected;
  }
  EXPECT_GT(matches, 1000);
}

TEST(Glob, NoPatternIsSlow) {
  // Step by step this would be some 10^10 comparisons.
  const std::string text(250, 'a');
  std::string many;
  for (int i = 0; i < 200; ++i) many += "a*";
  const std::array<Glob, 3> patterns{Glob("*" + std::string(124, 'a') + "b"), Glob(many + "b"), Glob("*" + std::string(124, '?') + "b")};
  const auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < 100000; ++i) ASSERT_FALSE(patterns[static_cast<std::size_t>(i % 3)].matches(text));
  EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(20));
}

TEST(Numbers, OnlyWholeNumbers) {
  EXPECT_EQ(parse_unsigned("0"), 0U);
  EXPECT_EQ(parse_unsigned("18446744073709551615"), UINT64_MAX);
  for (const char* bad : {"", "-5", "+5", "5x", "ten", " 5", "5 ", "18446744073709551616", "0x10", "1.5"}) {
    EXPECT_FALSE(parse_unsigned(bad)) << bad;
  }
  EXPECT_EQ(parse_size("512"), 512U);
  EXPECT_EQ(parse_size("64K"), 65536U);
  EXPECT_EQ(parse_size("256M"), 268435456U);
  EXPECT_EQ(parse_size("1G"), 1073741824U);
  for (const char* bad : {"", "K", "64k", "64KB", "1.5M", "-1K", "99999999999999999999G", "17179869184G"}) EXPECT_FALSE(parse_size(bad)) << bad;
  EXPECT_EQ(parse_milliseconds("500ms"), 500U);
  EXPECT_EQ(parse_milliseconds("30s"), 30000U);
  EXPECT_EQ(parse_milliseconds("5m"), 300000U);
  EXPECT_EQ(parse_milliseconds("1h"), 3600000U);
  for (const char* bad : {"", "s", "30", "30 s", "-1s", "5d", "ms"}) EXPECT_FALSE(parse_milliseconds(bad)) << bad;
}

TEST(Hex, BothWays) {
  EXPECT_EQ(to_hex("\x00\xFFz"s), "00ff7a");
  EXPECT_EQ(from_hex("00Ff7A"), "\x00\xFFz"s);
  EXPECT_FALSE(from_hex("0"));
  EXPECT_FALSE(from_hex("0g"));
}

TEST(Hints, NearestName) {
  const std::vector<std::string> names = {"listen", "store", "history", "heartbeat"};
  EXPECT_EQ(closest("listn", names), "listen");
  EXPECT_EQ(closest("hearbeat", names), "heartbeat");
  EXPECT_EQ(closest("completely", names), "");
}

TEST(Times, Rfc3339) {
  EXPECT_EQ(format_time(0), "1970-01-01T00:00:00Z");
  EXPECT_EQ(format_time(1773480413000), "2026-03-14T09:26:53Z");
  EXPECT_EQ(format_time(1773480413999), "2026-03-14T09:26:53Z");
  EXPECT_EQ(format_time(-1), "1969-12-31T23:59:59Z");
  EXPECT_EQ(format_time(-1000), "1969-12-31T23:59:59Z");
  EXPECT_EQ(format_time(0, true).size(), std::string("1970-01-01T00:00:00+00:00").size());
  EXPECT_EQ(format_duration(999), "999ms");
  EXPECT_EQ(format_duration(61000), "1m1s");
  EXPECT_EQ(format_duration(90061000), "1d1h");
}

TEST(Types, Names) {
  for (const ValueType type : {ValueType::string, ValueType::json, ValueType::list, ValueType::map}) EXPECT_EQ(parse_type(type_name(type)), type);
  for (const Role role : {Role::admin, Role::reader, Role::agent, Role::follower}) EXPECT_EQ(parse_role(role_name(role)), role);
  EXPECT_FALSE(parse_type("s"));
  EXPECT_FALSE(parse_type(""));
  EXPECT_FALSE(parse_role("root"));
}

}  // namespace
}  // namespace vitefa
