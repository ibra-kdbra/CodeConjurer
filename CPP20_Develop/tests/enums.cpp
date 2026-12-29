#include <kit/compare.hpp>
#include <kit/enums.hpp>
#include <kit/format.hpp>

#include <gtest/gtest.h>

#include <climits>
#include <cstdint>
#include <iomanip>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
template <int A, int B> struct sum_of {
    static constexpr int value = A + B;
};
constexpr int product(int a, int b) { return a * b; }
} // namespace

namespace shop::fruits {
KIT_ENUM(Fruit, int, Apple = 1, Cherry, Pear = 3);
}
using shop::fruits::Fruit;

KIT_ENUM(NoValues, int, First, Second, Third);
KIT_ENUM(Shifted, int, Low = -2, Mid, High = Mid + 5);
KIT_ENUM(Rights, int, R, W, X, All = R | W | X, Next);
KIT_ENUM(Letters, int, Tab = '\t', Quote = '\'', Comma = ',');
KIT_ENUM(Separated, int, Big = 1'000, Next);
KIT_ENUM(Negative, int, A = -7, B = -3);
KIT_ENUM(Same, int, One = 1, Uno = 1, Two, Dos = Two, Eins = One);
KIT_ENUM(Difficult, long long,
         Template = sum_of<1, 2>::value,       // a comma, in template arguments
         Function = product(4, 5), Braces = std::pair{4, 5}.second,
         /* a comment, */ Double_quote = '"', Backslash = '\\', Größe = 7, Straße,
         Less = 1 < 2, Greater = 2 > 1, Equal = 1 == 1, AtMost = Less <= Greater, Shift = 256 >> 4, NotEqual = Less != Greater,
         Size = sizeof("a, b = \"c\", d"), Many = sum_of<3, sum_of<4, 5>::value>::value, LessAndGreater = (1 < 2) + (2 > 1),
         Last = INT64_MAX, );
KIT_ENUM(Byte, std::uint8_t, Zero, Half = 128, Full = 255);
KIT_ENUM(SignedByte, std::int8_t, Smallest = -128, Middle = 0, Largest = 127);
KIT_ENUM(Word, std::uint16_t, Zero, Full = 0xffff);
KIT_ENUM(SignedWord, std::int16_t, Smallest = -32768, Largest = 32767);
KIT_ENUM(Number, std::uint32_t, Zero, Full = 4294967295);
KIT_ENUM(SignedNumber, std::int32_t, Smallest = INT_MIN, Largest = INT_MAX);
KIT_ENUM(Wide, std::uint64_t, Zero, Full = 18446744073709551615u);
KIT_ENUM(SignedWide, std::int64_t, Smallest = INT64_MIN, Largest = INT64_MAX);
KIT_ENUM(Character, char, Small = 'a', NextOne, Digit = '0');
KIT_ENUM(Answer, bool, No, Yes);
KIT_ENUM(Only, int, One);

struct holder {
    KIT_ENUM(Inside, short, A, B = 5);
    Inside member = Inside::B;

private:
    KIT_ENUM(Private, int, X, Y);

public:
    static std::size_t private_count() { return kit::enum_count<Private>; }
};

#include "thousand.hpp"

namespace {

TEST(Enum, CanHaveManyEnumerators)
{
    static_assert(kit::enum_count<Thousand> == 1000);
    for (int i = 0; i < 1000; ++i) {
        const auto member = kit::enum_members<Thousand>()[static_cast<std::size_t>(i)];
        ASSERT_EQ(member.name, "Number" + std::to_string(i));
        ASSERT_EQ(static_cast<int>(member.value), i * 7919 % 100003 - 50000);
        ASSERT_EQ(*kit::name_of(member.value), member.name);
        ASSERT_TRUE(kit::enum_from_name<Thousand>(member.name) == member.value);
    }
    EXPECT_FALSE(kit::is_member<Thousand>(1 - 50000));
}

// The names and values are compared with what the compiler gives for each enumerator.
#define EXPECT_MEMBER(Enum, number, Name)                                                                                                \
    do {                                                                                                                                 \
        const auto member = kit::enum_members<Enum>()[number];                                                                           \
        EXPECT_EQ(member.name, #Name);                                                                                                   \
        EXPECT_EQ(member.position, static_cast<std::size_t>(number));                                                                    \
        EXPECT_TRUE(member.value == Enum::Name) << #Name << ' ' << kit::describe(member.value);                                          \
        EXPECT_TRUE(kit::enum_from_name<Enum>(#Name) == Enum::Name);                                                                     \
        EXPECT_TRUE(kit::is_member(Enum::Name));                                                                                         \
    } while (false)

TEST(Enum, HasNamesAndValues)
{
    static_assert(kit::enum_count<Fruit> == 3 && kit::enum_count<Difficult> == 17 && kit::enum_count<Only> == 1);
    EXPECT_MEMBER(NoValues, 0, First);
    EXPECT_MEMBER(NoValues, 2, Third);
    EXPECT_MEMBER(Shifted, 0, Low);
    EXPECT_MEMBER(Shifted, 1, Mid);
    EXPECT_MEMBER(Shifted, 2, High);
    EXPECT_EQ(static_cast<int>(kit::enum_members<Shifted>()[2].value), 4);
    EXPECT_MEMBER(Rights, 3, All);
    EXPECT_MEMBER(Rights, 4, Next);
    EXPECT_EQ(static_cast<int>(kit::enum_members<Rights>()[4].value), 4);
    EXPECT_MEMBER(Letters, 0, Tab);
    EXPECT_MEMBER(Letters, 1, Quote);
    EXPECT_MEMBER(Letters, 2, Comma);
    EXPECT_MEMBER(Separated, 0, Big);
    EXPECT_MEMBER(Separated, 1, Next);
    EXPECT_EQ(static_cast<int>(kit::enum_members<Separated>()[1].value), 1001);
    EXPECT_MEMBER(Only, 0, One);
}

TEST(Enum, UnderstandsDifficultValues)
{
    EXPECT_MEMBER(Difficult, 0, Template);
    EXPECT_MEMBER(Difficult, 1, Function);
    EXPECT_MEMBER(Difficult, 2, Braces);
    EXPECT_MEMBER(Difficult, 3, Double_quote);
    EXPECT_MEMBER(Difficult, 4, Backslash);
    EXPECT_MEMBER(Difficult, 5, Größe);
    EXPECT_MEMBER(Difficult, 6, Straße);
    EXPECT_MEMBER(Difficult, 7, Less);
    EXPECT_MEMBER(Difficult, 8, Greater);
    EXPECT_MEMBER(Difficult, 9, Equal);
    EXPECT_MEMBER(Difficult, 10, AtMost);
    EXPECT_MEMBER(Difficult, 11, Shift);
    EXPECT_MEMBER(Difficult, 12, NotEqual);
    EXPECT_MEMBER(Difficult, 13, Size);
    EXPECT_MEMBER(Difficult, 14, Many);
    EXPECT_MEMBER(Difficult, 15, LessAndGreater);
    EXPECT_MEMBER(Difficult, 16, Last);
}

template <class E> void check_limits(E smallest, E largest)
{
    EXPECT_TRUE(kit::enum_smallest<E>() == smallest);
    EXPECT_TRUE(kit::enum_largest<E>() == largest);
    EXPECT_TRUE(kit::is_member(smallest) && kit::is_member(largest));
}
TEST(Enum, KnowsAllUnderlyingTypes)
{
    check_limits(Byte::Zero, Byte::Full);
    check_limits(SignedByte::Smallest, SignedByte::Largest);
    check_limits(Word::Zero, Word::Full);
    check_limits(SignedWord::Smallest, SignedWord::Largest);
    check_limits(Number::Zero, Number::Full);
    check_limits(SignedNumber::Smallest, SignedNumber::Largest);
    check_limits(Wide::Zero, Wide::Full);
    check_limits(SignedWide::Smallest, SignedWide::Largest);
    check_limits(Character::Digit, Character::NextOne);
    check_limits(Answer::No, Answer::Yes);
    check_limits(Negative::A, Negative::B);
    EXPECT_EQ(kit::describe(Wide::Full), "Full (18446744073709551615)");
    EXPECT_EQ(kit::describe(SignedWide::Smallest), "Smallest (-9223372036854775808)");
    EXPECT_EQ(kit::describe(Character::NextOne), "NextOne (98)");
    EXPECT_EQ(kit::describe(Answer::Yes), "Yes (1)");
    EXPECT_EQ(kit::describe(Byte::Half), "Half (128)");
}

TEST(Enum, HasNamespaces)
{
    EXPECT_EQ(kit::enum_name<Fruit>(), "Fruit");
    EXPECT_EQ(kit::full_enum_name<Fruit>(), "shop::fruits::Fruit");
    EXPECT_EQ(kit::full_enum_name<holder::Inside>(), "holder::Inside");
    EXPECT_EQ(kit::full_enum_name<Only>(), "Only");
    EXPECT_EQ(*kit::name_of(holder().member), "B");
    EXPECT_EQ(holder::private_count(), 2u);
    static_assert(kit::inspectable_enum<Fruit> && !kit::inspectable_enum<std::byte> && !kit::inspectable_enum<int>);
}

TEST(Enum, FindsNames)
{
    static_assert(*kit::name_of(Fruit::Pear) == "Pear" && !kit::name_of(Fruit{5}));
    EXPECT_EQ(*kit::name_of(Same::Uno), "One") << "the one that is declared first";
    EXPECT_EQ(*kit::name_of(Same::Dos), "Two");
    EXPECT_TRUE(kit::enum_from_name<Same>("Eins") == Same::One);
    EXPECT_FALSE(kit::enum_from_name<Fruit>("pear"));
    EXPECT_FALSE(kit::enum_from_name<Fruit>(""));
    EXPECT_FALSE(kit::enum_from_name<Fruit>("Pea"));
    EXPECT_TRUE(kit::enum_from_name_ignoring_case<Fruit>("pEAR") == Fruit::Pear);
    EXPECT_FALSE(kit::enum_from_name_ignoring_case<Fruit>("pears"));
    EXPECT_TRUE(kit::enum_from_name_ignoring_case<Difficult>("größe") == Difficult::Größe);
}

TEST(Enum, NeverCutsNumbers)
{
    static_assert(kit::is_member<Byte>(255) && !kit::is_member<Byte>(256) && !kit::is_member<Byte>(-1) && !kit::is_member<Byte>(511));
    static_assert(kit::is_member<SignedByte>(-128) && !kit::is_member<SignedByte>(128u) && !kit::is_member<SignedByte>(0xffffff80u));
    static_assert(kit::is_member<Wide>(18446744073709551615u) && !kit::is_member<Wide>(-1));
    static_assert(kit::is_member<Answer>(1) && !kit::is_member<Answer>(2));
    EXPECT_TRUE(kit::enum_from_number<Fruit>(3L) == Fruit::Pear);
    EXPECT_FALSE(kit::enum_from_number<Fruit>(4294967299));
}

template <class Character = char, class T> std::basic_string<Character> shown(const T& value, int width = 0)
{
    std::basic_ostringstream<Character> out;
    out << std::setw(width) << value << '|';
    return out.str();
}
TEST(Enum, IsPrinted)
{
    EXPECT_EQ(shown(Fruit::Pear), "Pear (3)|");
    EXPECT_EQ(shown(Fruit{5}), "[unknown] (5)|");
    EXPECT_EQ(shown(Byte::Zero), "Zero (0)|") << "8 bits are a number, too";
    EXPECT_EQ(shown(Fruit::Pear, 10), "  Pear (3)|");
    EXPECT_EQ(shown<wchar_t>(Fruit::Pear), L"Pear (3)|");
    EXPECT_EQ(shown(holder::Inside::A), "A (0)|");
    EXPECT_EQ(shown(Difficult::Größe, 12), " Größe (7)|") << "the width counts bytes, as for a std::string";
    EXPECT_EQ(shown<wchar_t>(Difficult::Größe, 9), L"Größe (7)|");
#ifdef KIT_HAS_STD_FORMAT
    EXPECT_EQ(std::format("{:>10}|{}", Fruit::Pear, Fruit{5}), "  Pear (3)|[unknown] (5)");
#endif
}

KIT_ENUM(Mode, unsigned char, Read = 1, Write = 2, Run = 4, Change = Read | Write, High = 48);
KIT_ENUM(Zeroed, int, None, One = 1, Top = INT_MIN);
TEST(Enum, ShowsFlags)
{
    EXPECT_EQ(kit::describe_flags(Mode::Read), "Read");
    EXPECT_EQ(kit::describe_flags(Mode(5)), "Read | Run");
    EXPECT_EQ(kit::describe_flags(Mode::Change), "Read | Write");
    EXPECT_EQ(kit::describe_flags(Mode(1 | 48 | 128)), "Read | High | 128");
    EXPECT_EQ(kit::describe_flags(Mode(1 | 2 | 64)), "Read | Write | 64");
    EXPECT_EQ(kit::describe_flags(Mode(16)), "16");
    EXPECT_EQ(kit::describe_flags(Mode(0)), "0");
    EXPECT_EQ(kit::describe_flags(Zeroed(0)), "None");
    EXPECT_EQ(kit::describe_flags(Zeroed(INT_MIN + 1)), "One | Top");
}

TEST(Enum, WorksInContainersAndSwitches)
{
    std::map<Fruit, int> ordered{{Fruit::Pear, 1}};
    std::unordered_map<Fruit, int> unordered{{Fruit::Pear, 1}};
    EXPECT_EQ(ordered[Fruit::Pear] + unordered[Fruit::Pear], 2);
    switch (Fruit::Pear) {
    case Fruit::Apple:
    case Fruit::Cherry: FAIL(); break;
    case Fruit::Pear: break;
    }
}

} // namespace
