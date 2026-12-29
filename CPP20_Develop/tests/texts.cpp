#include <kit/array.hpp>
#include <kit/hash.hpp>
#include <kit/stream.hpp>
#include <kit/text.hpp>

#include <gtest/gtest.h>

#include <climits>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <random>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using kit::concat;
using kit::exact_text;
using kit::fixed_text;
using kit::join;
using kit::join_all;
using kit::number;
using kit::text_view;
using namespace std::string_literals;
using namespace std::string_view_literals;

namespace {

static_assert(sizeof(text_view) == sizeof(std::string_view) && std::is_trivially_copyable_v<text_view>);

TEST(TextView, KnowsWhetherAZeroByteFollows)
{
    const std::string standard = "standard";
    EXPECT_TRUE(text_view("literal").is_terminated());
    EXPECT_TRUE(text_view().is_terminated());
    EXPECT_TRUE(text_view(standard).is_terminated());
    EXPECT_STREQ(text_view(standard).c_str(), "standard");
    EXPECT_FALSE(text_view(std::string_view(standard)).is_terminated());
    EXPECT_FALSE(text_view("abc", 3).is_terminated());
    EXPECT_TRUE(text_view::from_c_string("abc").is_terminated());
    EXPECT_TRUE(text_view(standard).last(3).is_terminated());
    EXPECT_FALSE(text_view(standard).first(3).is_terminated());
    EXPECT_TRUE(text_view(standard).first(8).is_terminated());
    EXPECT_EQ(text_view(standard).first(3).with_c_string([](const char* text) { return std::strlen(text); }), 3u);
    EXPECT_EQ(text_view(standard).with_c_string([](const char* text) { return text; }), standard.c_str()) << "no copy";
}

TEST(TextView, KeepsZeroBytes)
{
    constexpr text_view inside = "a\0b";
    static_assert(inside.size() == 3);
    EXPECT_EQ(inside.str(), "a\0b"s);
    EXPECT_EQ(fixed_text("a\0b\0").size(), 4u);
    EXPECT_EQ(text_view::from_c_string("a\0b").size(), 1u);
    EXPECT_EQ(concat(inside, '\0').str(), "a\0b\0"s);
}

TEST(TextView, IsMadeFromRangesOfCharacters)
{
    const std::vector<char> characters{'x', 'y'};
    EXPECT_EQ(text_view(characters), "xy");
    const kit::growing_array<char> own('x', 'y');
    EXPECT_EQ(text_view(own), "xy");
    const char no_end[2] = {'x', 'y'};
    EXPECT_EQ(text_view(no_end), "xy");
    EXPECT_FALSE(text_view(no_end).is_terminated());
    static_assert(!std::is_constructible_v<text_view, char (&)[5]>, "a buffer is rarely full");
    static_assert(!std::is_constructible_v<text_view, const char*>, "from_c_string has to be written");
    static_assert(!std::is_constructible_v<text_view, std::vector<int>>);
}

TEST(TextView, ComparesBytes)
{
    const text_view view = "b";
    const std::string standard = "b";
    EXPECT_TRUE(view == "b" && "b" == view && view == standard && standard == view && view == "b"sv && "b"sv == view);
    EXPECT_TRUE(view > "a" && "a" < view && view < "c"s && "c"sv > view && view <= standard);
    EXPECT_TRUE(text_view("\x7f") < "\x80") << "bytes are unsigned";
    EXPECT_TRUE(text_view("a") < "a\0"sv);
    EXPECT_TRUE(text_view("abc", 2) == text_view("ab"));
    EXPECT_TRUE(text_view("") == text_view());
    EXPECT_EQ(std::hash<text_view>{}(view), std::hash<std::string>{}(standard));
    EXPECT_EQ(std::hash<fixed_text<4>>{}(fixed_text<4>("b")), std::hash<std::string>{}(standard));
    std::unordered_map<std::string, int, std::hash<text_view>, std::equal_to<>> map{{"key", 1}};
    EXPECT_EQ(map.find(text_view("key"))->second, 1);
}

TEST(TextView, GivesParts)
{
    const text_view all = "abcde";
    EXPECT_EQ(all.first(2), "ab");
    EXPECT_EQ(all.without_first(2), "cde");
    EXPECT_EQ(all.last(2), "de");
    EXPECT_EQ(all.without_last(2), "abc");
    EXPECT_EQ(all.middle(1, 3), "bcd");
    EXPECT_EQ(all.first_at_most(9), "abcde");
    EXPECT_EQ(all.last_at_most(9), "abcde");
    EXPECT_EQ(all.without_first_at_most(9), "");
    EXPECT_EQ(all.without_last_at_most(9), "");
    EXPECT_EQ(all.middle_at_most(4, 9), "e");
    EXPECT_EQ(all[4], 'e');
    EXPECT_THROW(static_cast<void>(all.at(5)), std::out_of_range);
}

TEST(TextView, HasNoLimitAt4GiB)
{
    // Only the size is asked for; the characters are never touched.
    const std::size_t size = 4294967301u;
    const char one = 'x';
    EXPECT_EQ(text_view(&one, size).size(), size);
    EXPECT_EQ(std::string_view(text_view(&one, size)).size(), size);
}

template <fixed_text Name> struct column {
    static constexpr text_view name = Name;
};
TEST(FixedText, IsATemplateArgument)
{
    static_assert(column<"age">::name == "age" && column<"age">::name.is_terminated());
    static_assert(std::is_same_v<column<"age">, column<fixed_text("age")>>);
    static_assert(!std::is_same_v<column<"age">, column<"ages">>);
    constexpr auto shortened = [] {
        fixed_text<3> text("xyz");
        text.clear();
        text.append("a");
        return text;
    }();
    static_assert(std::is_same_v<column<shortened>, column<fixed_text<3>("a")>>, "unused characters are zero");
}
TEST(FixedText, HasACapacity)
{
    fixed_text<5> text("abc");
    EXPECT_STREQ(text.c_str(), "abc");
    text.append(text.view().first(2));
    EXPECT_TRUE(text == "abcab" && text == "abcab"s && text == fixed_text<9>("abcab") && text != "abc" && text > "abc" && text < "b"s);
    EXPECT_THROW(text.append("x"), std::length_error);
    EXPECT_THROW(fixed_text<2>(text_view("abc")), std::length_error);
    EXPECT_EQ(text.view(), "abcab");
    EXPECT_TRUE(text.view().is_terminated());
    EXPECT_TRUE(fixed_text<0>().view().empty());
}

// ---- numbers ----

template <class T> void check_number(T value)
{
    std::ostringstream expected;
    expected << +value;
    EXPECT_EQ(concat(number(value)).str(), expected.str());
}
template <class T> void check_limits()
{
    check_number(std::numeric_limits<T>::min());
    check_number(std::numeric_limits<T>::max());
    check_number(T{0});
    check_number(T{1});
    check_number(static_cast<T>(std::numeric_limits<T>::max() - 1));
    check_number(static_cast<T>(-1));
}
TEST(Number, KnowsAllIntegers)
{
    check_limits<signed char>();
    check_limits<unsigned char>();
    check_limits<short>();
    check_limits<unsigned short>();
    check_limits<int>();
    check_limits<unsigned>();
    check_limits<long>();
    check_limits<unsigned long>();
    check_limits<long long>();
    check_limits<unsigned long long>();
    static_assert(exact_text([] { return concat(INT_MIN); }) == "-2147483648");
    static_assert(exact_text([] { return concat(INT_MAX); }) == "2147483647");
    static_assert(exact_text([] { return concat(ULLONG_MAX); }) == "18446744073709551615");
    static_assert(exact_text([] { return concat(0); }) == "0");
    static_assert(exact_text([] { return concat(LLONG_MIN); }) == "-9223372036854775808");
}
TEST(Number, KnowsAllBases)
{
    std::mt19937_64 random(5);
    for (int base = 2; base <= 36; ++base)
        for (int i = 0; i < 200; ++i) {
            const auto value = static_cast<long long>(random() >> (random() % 64));
            const std::string text = concat(number(value, base)).str();
            char* end = nullptr;
            EXPECT_EQ(std::strtoll(text.c_str(), &end, base), value) << text << " base " << base;
            EXPECT_EQ(*end, '\0');
            EXPECT_TRUE(text.size() < 2 || text.find('0') != (text[0] == '-' ? 1u : 0u)) << "no leading zeros";
        }
    EXPECT_EQ(concat(number(LLONG_MIN, 2)).str(), "-1" + std::string(63, '0'));
    EXPECT_EQ(concat(number(255, 16), number(35, 36)).str(), "ffz");
    EXPECT_EQ(concat(number(5, 10, 3), number(-5, 10, 3), number(12345, 10, 3), number(0, 2, 8)).str(), "005-0051234500000000");
}

// ---- concatenation ----

TEST(Concat, KeepsCharactersAndNumbersApart)
{
    const char letter = '*';
    const std::uint8_t byte = 42;
    EXPECT_EQ(concat(letter, 42, byte, 'x', number('*'), number(true)).str(), "*4242x421");
}

constexpr auto title = exact_text([] { return concat("page ", 3, ' ', concat("of ", number(255, 16)), fixed_text("!")); });
static_assert(title == "page 3 of ff!" && title.size() == 13 && title.capacity() == 13);

TEST(Concat, WritesIntoABuffer)
{
    char buffer[8];
    std::memset(buffer, '#', sizeof buffer);
    const auto text = concat("abc", 12);
    EXPECT_EQ(text.size(), 5u);
    EXPECT_EQ(text.write_to(kit::slice(buffer).first(4)), 5u);
    EXPECT_EQ(std::string(buffer, 8), "########") << "too small: nothing is written";
    EXPECT_EQ(text.write_to(kit::slice(buffer).first(5)), 5u);
    EXPECT_EQ(std::string(buffer, 8), "abc12###");
    EXPECT_EQ(concat().write_to(kit::slice<char>()), 0u);
}

TEST(Concat, KeepsTemporaryTexts)
{
    const auto make = [](char c) { return std::string(100, c); };
    const auto text = concat(make('a'), ' ', concat(make('b')));
    EXPECT_EQ(text.str(), make('a') + ' ' + make('b'));
    const auto twice = concat(text, text);
    EXPECT_EQ(twice.size(), 402u);
    EXPECT_EQ(twice.str(), text.str() + text.str());
    std::string named = "named";
    const auto refers = concat(named);
    named = "other";
    EXPECT_EQ(refers.str(), "other") << "texts with a name are only referred to";
}

TEST(Join, PutsSeparatorsBetween)
{
    const std::string separator = ", ";
    const std::vector<std::string> names{"a", "b", ""};
    EXPECT_EQ(join(separator).str(), "");
    EXPECT_EQ(join(separator, "a").str(), "a");
    EXPECT_EQ(join(separator, names[0], 2, 'c').str(), "a, 2, c");
    EXPECT_EQ(join("", 1, 2).str(), "12");
    EXPECT_EQ(join(separator, "", "").str(), ", ");
    EXPECT_EQ(join_all(separator, names).str(), "a, b, ");
    EXPECT_EQ(join_all(separator, std::vector<int>{}).str(), "");
    EXPECT_EQ(join_all("-", std::vector<int>{1}).str(), "1");
    EXPECT_EQ(join_all("-", std::vector<int>{1, -2, 3}).str(), "1--2-3");
    static_assert(exact_text([] { return join(" | ", "R", "W"); }) == "R | W");
}

TEST(Concat, BehavesLikeString)
{
    std::mt19937 random(11);
    for (int round = 0; round < 2000; ++round) {
        std::vector<std::string> parts(random() % 6);
        for (std::string& part : parts)
            part = std::string(random() % 30, static_cast<char>('a' + random() % 26));
        const std::string separator(random() % 3, '-');
        std::string joined;
        for (std::size_t i = 0; i < parts.size(); ++i)
            joined += (i ? separator : "") + parts[i];
        const int value = static_cast<int>(random());
        ASSERT_EQ(join_all(separator, parts).str(), joined);
        ASSERT_EQ(concat(joined, value, separator).str(), joined + std::to_string(value) + separator);
    }
}

template <class T> std::string shown(const T& value, int width, char fill = ' ', bool left = false)
{
    std::ostringstream out;
    out << std::setw(width) << std::setfill(fill) << (left ? std::left : std::right) << value << '|' << 1;
    return out.str();
}
TEST(TextOutput, RespectsTheWidth)
{
    EXPECT_EQ(shown(text_view("abc"), 6), "   abc|1");
    EXPECT_EQ(shown(text_view("abc"), 6, '.', true), "abc...|1");
    EXPECT_EQ(shown(fixed_text("abc"), 4), " abc|1");
    EXPECT_EQ(shown(concat("a", 1, 'b'), 5), "  a1b|1");
    EXPECT_EQ(shown(join_all(",", std::vector{1, 2}), 5), "  1,2|1");
    EXPECT_EQ(shown(text_view("abc"), 2), "abc|1");
}

} // namespace
