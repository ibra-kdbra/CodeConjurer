// in and not_in
#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <deque>
#include <forward_list>
#include <initializer_list>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <opword/membership.hpp>

namespace {

using namespace opword::words;

TEST(Membership, CharactersInTexts)
{
    static_assert('a' <in> "abc" && !('x' <in> "abc") && 'x' <not_in> "abc" && 'x' <!in> "abc");
    static_assert(!('\0' <in> "abc"));
    EXPECT_FALSE('\0' <in> "abc");
    EXPECT_TRUE('\0' <in> std::string("a\0b", 3));
    EXPECT_FALSE('b' <in> "a\0b");
    EXPECT_TRUE('b' <in> std::string_view("abc"));
    char const no_end[3] = {'a', 'b', 'c'};
    EXPECT_TRUE('c' <in> no_end);
    EXPECT_FALSE('\0' <in> no_end);
    char const* const pointer = "abc";
    EXPECT_TRUE('c' <in> pointer);
    EXPECT_TRUE(L'c' <in> L"abc");
}

TEST(Membership, TextsInTexts)
{
    static_assert("bcd" <in> "abcde");
    std::string const text = "abcde";
    EXPECT_TRUE("bcd" <in> text);
    EXPECT_TRUE(text <in> "xabcdex");
    EXPECT_TRUE(std::string_view("cd") <in> text);
    EXPECT_TRUE(text <not_in> "abcd");
    EXPECT_TRUE("" <in> text and "" <in> "" and std::string() <in> "abc");
    EXPECT_FALSE("ac" <in> text);
    EXPECT_TRUE(std::string("a\0", 2) <in> std::string("ba\0", 3));
}

TEST(Membership, NullPointersContainNothing)
{
    char const* const none = nullptr;
    EXPECT_FALSE('a' <in> none);
    EXPECT_FALSE("a" <in> none);
    EXPECT_FALSE("" <in> none);
    EXPECT_FALSE(none <in> "abc");
    EXPECT_TRUE('a' <not_in> none);
}

TEST(Membership, SequencesOfAllKinds)
{
    constexpr int array[] = {1, 2, 3};
    static_assert(2 <in> array && 2L <in> array && !(4 <in> array) && 2.0 <in> array);
    static_assert(2 <in> std::array<long, 2>{1, 2});
    int const numbers[] = {1, 2, 3};
    EXPECT_TRUE(2L <in> numbers);
    EXPECT_TRUE(2 <in> std::vector<int>({1, 2}));
    EXPECT_TRUE(2 <in> std::list<int>({1, 2}));
    EXPECT_TRUE(2 <in> std::forward_list<int>({1, 2}));
    EXPECT_TRUE(2 <in> std::deque<int>({1, 2}));
    EXPECT_TRUE((2 <in> std::initializer_list<int>{1, 2}));
    EXPECT_FALSE(2 <in> std::vector<int>());
    EXPECT_TRUE(true <in> std::vector<bool>({false, true}));
    EXPECT_FALSE(true <in> std::vector<bool>({false, false}));
}

TEST(Membership, IntegersAreComparedByValue)
{
    EXPECT_FALSE(-1 <in> std::vector<unsigned>({4294967295u}));
    EXPECT_FALSE(-1 <in> std::set<unsigned>({4294967295u}));
    EXPECT_FALSE(-1 <in> std::unordered_set<unsigned>({4294967295u}));
    EXPECT_FALSE((-1 <in> std::map<unsigned, int>({{4294967295u, 0}})));
    EXPECT_FALSE((-1 <in> std::set<unsigned, std::less<>>({4294967295u})));
    EXPECT_TRUE(4294967295ll <in> std::set<unsigned>({4294967295u}));
    EXPECT_FALSE(4294967296ll <in> std::set<unsigned>({0u}));
    EXPECT_FALSE(256 <in> std::set<unsigned char>({static_cast<unsigned char>(0)}));
}

TEST(Membership, FloatingPointInSets)
{
    double const nan = std::numeric_limits<double>::quiet_NaN();
    double const infinity = std::numeric_limits<double>::infinity();
    std::set<int> const integers{0, 2, std::numeric_limits<int>::max()};
    EXPECT_TRUE(2.0 <in> integers);
    EXPECT_FALSE(2.5 <in> integers);
    EXPECT_FALSE(1e300 <in> integers);
    EXPECT_FALSE(-1e300 <in> integers);
    EXPECT_FALSE(nan <in> integers);
    EXPECT_FALSE(infinity <in> integers);
    EXPECT_TRUE(2147483647.0 <in> integers);
    EXPECT_FALSE(2147483648.0 <in> integers);
    std::set<unsigned long long> const large{std::numeric_limits<unsigned long long>::max(), 0};
    EXPECT_FALSE(-0.5 <in> large);
    EXPECT_FALSE(18446744073709551616.0 <in> large);

    std::set<float> const floats{0.1F, 1.0F, std::numeric_limits<float>::infinity()};
    EXPECT_FALSE(0.1 <in> floats);
    EXPECT_TRUE(0.1F <in> floats);
    EXPECT_TRUE(1.0 <in> floats);
    EXPECT_FALSE(1e300 <in> floats);
    EXPECT_TRUE(infinity <in> floats);
    EXPECT_FALSE(nan <in> floats);
    EXPECT_TRUE(1 <in> floats);
    std::set<double> const doubles{1.0, 2.0};
    EXPECT_FALSE(nan <in> doubles);
    EXPECT_TRUE(2 <in> doubles);
    EXPECT_FALSE(nan <in> std::vector<double>({nan}));
}

TEST(Membership, TextsInContainers)
{
    std::vector<std::string> const words{"one", "two"};
    EXPECT_TRUE("two" <in> words);
    EXPECT_TRUE(std::string_view("two") <in> words);
    EXPECT_TRUE("three" <not_in> words);
    std::vector<char const*> const literals{"one", "two"};
    char two[] = "two";
    EXPECT_TRUE(two <in> literals);
    EXPECT_TRUE(std::string("two") <in> literals);
    EXPECT_TRUE("two" <in> std::vector<std::string_view>({"one", "two"}));
}

struct compare_texts {
    bool operator()(char const* a, char const* b) const { return std::string_view(a) < std::string_view(b); }
};

TEST(Membership, TextsAsKeys)
{
    std::set<std::string> const plain{"one", "two"};
    std::set<std::string, std::less<>> const transparent{"one", "two"};
    std::map<std::string, int> const map{{"one", 1}, {"two", 2}};
    std::unordered_map<std::string, int> const hashed{{"one", 1}, {"two", 2}};
    std::set<std::string_view> const views{"one", "two"};
    char const buffer[4] = {'t', 'w', 'o', 'x'};
    char const* const none = nullptr;
    std::string const long_text = "two";

    EXPECT_TRUE("two" <in> plain and "two" <in> transparent and "two" <in> map and "two" <in> hashed);
    EXPECT_TRUE("two" <in> views and long_text <in> views and long_text <in> plain and long_text <in> transparent);
    EXPECT_TRUE(std::string_view("two") <in> plain and std::string_view("two") <in> map);
    EXPECT_FALSE(buffer <in> plain);
    EXPECT_FALSE(none <in> plain);
    EXPECT_FALSE(none <in> views);
    EXPECT_FALSE("three" <in> hashed);

    char two[] = "two";
    std::set<char const*> const addresses{"one", "two"};
    EXPECT_TRUE(two <in> addresses);
    EXPECT_TRUE(std::string("two") <in> addresses);
    EXPECT_FALSE("three" <in> addresses);
    EXPECT_FALSE(none <in> addresses);
    std::set<char const*, compare_texts> const texts{"one", "two"};
    EXPECT_TRUE(two <in> texts);
    EXPECT_FALSE(none <in> texts);
}

struct remainder_order {
    bool operator()(int a, int b) const { return a % 10 < b % 10; }
};

// Counts how often the container is searched with its own means and how often it is walked through.
struct own_container {
    using key_type = std::string;
    mutable int searches = 0;
    mutable int walks = 0;
    int const* find(int key) const
    {
        ++searches;
        return key == 7 ? values : values + 1;
    }
    int const* begin() const
    {
        ++walks;
        return values;
    }
    int const* end() const { return values + 1; }
    int values[1] = {7};
};

TEST(Membership, KeysAreSearchedByTheContainer)
{
    std::set<int, remainder_order> const by_last_digit{1, 2, 3};
    EXPECT_TRUE(12 <in> by_last_digit);
    EXPECT_FALSE(14 <in> by_last_digit);
    own_container const own;
    EXPECT_TRUE(7 <in> own);
    EXPECT_FALSE(8 <in> own);
    EXPECT_EQ(own.searches, 2);
    EXPECT_EQ(own.walks, 0);
    int value = 0;
    EXPECT_TRUE(&value <in> std::set<int*>({&value}));
    EXPECT_FALSE(nullptr <in> std::set<int*>({&value}));
}

struct only_comparable {
    int value;
    friend bool operator==(only_comparable a, int b) { return a.value == b; }
};

TEST(Membership, KeysThatCanOnlyBeCompared)
{
    EXPECT_TRUE(only_comparable{2} <in> std::set<int>({1, 2}));
    EXPECT_TRUE((only_comparable{2} <in> std::map<int, char>({{2, 'a'}})));
    EXPECT_FALSE(only_comparable{3} <in> std::set<int>({1, 2}));
}

// A range that can only be walked through as a non-constant object and cannot be copied.
struct one_way {
    std::unique_ptr<int[]> values;
    int* begin() { return values.get(); }
    int* end() { return values.get() + 2; }
};
one_way make_one_way()
{
    one_way range{std::make_unique<int[]>(2)};
    range.values[1] = 5;
    return range;
}

TEST(Membership, ContainersAreNotCopied)
{
    one_way range = make_one_way();
    EXPECT_TRUE(5 <in> range);
    EXPECT_FALSE(6 <in> range);
    EXPECT_TRUE(5 <in> make_one_way());
    EXPECT_TRUE(5 <in> any_of(std::vector<int>(), make_one_way()));
    EXPECT_FALSE(6 <in> any_of(make_one_way(), range));
    EXPECT_TRUE(6 <in> std::vector<int>() or 5 <in> make_one_way());
    EXPECT_TRUE(range.values != nullptr);
    std::vector<std::unique_ptr<int>> pointers(2);
    EXPECT_TRUE(nullptr <in> pointers);
    EXPECT_TRUE(nullptr <in> std::move(pointers));
}

TEST(Membership, FurtherContainersAndChains)
{
    std::vector<int> const small{1, 2, 7};
    std::set<int> const large{0, 100};
    EXPECT_TRUE(100 <in> small or large);
    EXPECT_FALSE(100 <in> small and large);
    EXPECT_FALSE(0 <lt> 5 <in> small or large);  // 5 is searched in both, not 0
    EXPECT_TRUE(0 <lt> 100 <in> small or large);
    EXPECT_FALSE(200 <lt> 100 <in> small or large);
    EXPECT_TRUE(100 <in> any_of(small, large));
    EXPECT_FALSE(100 <in> all_of(small, large));
    EXPECT_TRUE(5 <not_in> small and large);
    EXPECT_TRUE(5 <in> none_of(small, large));
    EXPECT_TRUE(one_of(5, 7) <in> small);
    EXPECT_FALSE(all_of(5, 7) <in> small);
    std::vector<std::string> const words{"seven", "eight"};
    EXPECT_TRUE('e' <in> "seven" <in> words);
}

}  // namespace
