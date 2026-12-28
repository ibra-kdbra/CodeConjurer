// Operands that programs use less often: smart pointers, enumerations, wide texts, atomic numbers, views, own ranges.
#include <atomic>
#include <chrono>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#if __cplusplus >= 202002L && __has_include(<ranges>)
#include <compare>
#include <ranges>
#include <span>
#define HAS_RANGES 1
#endif

#include <opword/opword.hpp>

#include <gtest/gtest.h>

using namespace opword::words;

namespace {

enum class color { red, green };

struct base {
    virtual ~base() = default;
};
struct derived : base {};

int twice(int a) { return 2 * a; }

// begin() and end() exist for objects that are not constant only.
struct changing_range {
    int data[3] = {1, 2, 3};
    int* begin() { return data; }
    int* end() { return data + 3; }
};

// This find() answers with a bool, so it is not a search in the way of the standard containers.
struct with_other_find {
    int data[1] = {2};
    bool find(int v) const { return v == 1; }
    int const* begin() const { return data; }
    int const* end() const { return data + 1; }
};

TEST(UncommonTypes, Comparisons)
{
    EXPECT_TRUE(color::red <less> color::green);
    EXPECT_TRUE(std::optional<int>(3) <is> 3);
    EXPECT_TRUE(std::optional<int>() <is> std::nullopt);
    EXPECT_TRUE(L"abc" <is> std::wstring(L"abc"));
    EXPECT_TRUE(u"abc" <less> u"abd");
    EXPECT_TRUE(std::chrono::seconds(60) <is> std::chrono::minutes(1));
    EXPECT_TRUE(std::chrono::seconds(59) <less> std::chrono::minutes(1));
    std::atomic<int> number{4};
    EXPECT_TRUE(1 <lt> number <lt> 5);
    int volatile register_value = 5;
    EXPECT_TRUE(register_value <is> 4 or 5);
    std::vector<bool> const bits{true, false};
    EXPECT_TRUE(bits[0] <is> true);
    EXPECT_TRUE(bits[0] <is_not> bits[1]);
}

TEST(UncommonTypes, Pointers)
{
    auto const only = std::make_unique<int>(3);
    EXPECT_TRUE(only <is_not> nullptr and *only == 3);
    auto const child = std::make_shared<derived>();
    std::shared_ptr<base> const parent = child;
    EXPECT_TRUE(child <is> parent);
    derived object;
    base* const pointer = &object;
    EXPECT_TRUE(&object <is> pointer);
    int (*function)(int) = twice;
    EXPECT_TRUE(function <is> &twice);
    EXPECT_TRUE(function <is_not> nullptr);
}

TEST(UncommonTypes, Containers)
{
    std::unordered_set<std::string> const names{"a", "b"};
    EXPECT_TRUE("a" <in> names);
    EXPECT_TRUE(std::string_view("b") <in> names);
    std::set<std::string, std::less<>> const transparent{"a"};
    EXPECT_TRUE(std::string_view("a") <in> transparent);
    std::map<int, int> const map{{1, 2}};
    EXPECT_TRUE(1L <in> map);
    EXPECT_TRUE(4294967297LL <not_in> map);
    EXPECT_TRUE(1.5 <not_in> map);
    std::unordered_map<unsigned, int> const large{{4294967295U, 1}};
    EXPECT_TRUE(-1 <not_in> large);
    std::set<unsigned char> const small{1};
    EXPECT_TRUE(257 <not_in> small);
    std::vector<std::list<int>> const lists{{1, 2}, {3}};
    EXPECT_TRUE(std::list<int>{3} <in> lists);
    EXPECT_TRUE(L'b' <in> L"abc");
    EXPECT_TRUE(2 <in> changing_range());
    EXPECT_TRUE(9 <not_in> changing_range());
    EXPECT_TRUE(1 <not_in> with_other_find());
    EXPECT_TRUE(2 <in> with_other_find());
}

TEST(UncommonTypes, Choice)
{
    std::function<int()> const nine = [] { return 9; };
    std::function<int(int)> const next = [](int a) { return a + 1; };
    EXPECT_EQ((match(1) |when| 1 |then| next |otherwise| nine), 2);
    EXPECT_EQ((match(2) |when| 1 |then| next |otherwise| nine), 9);
    auto const inner = [] { return match(2) |when| 2 |then| [] { return std::string("inside"); }; };
    auto const nested = match(1) |when| 1 |then| inner;
    EXPECT_EQ(nested->value(), "inside");
    std::vector<int> numbers{1, 2, 3};
    match(numbers[1]) |when| 2 |then| [](int& e) { e = 20; } |otherwise| [] {};
    EXPECT_EQ(numbers[1], 20);
}

#ifdef HAS_RANGES
struct version {
    int major_number, minor_number;
    auto operator<=>(version const&) const = default;
};

TEST(UncommonTypes, ThoseOfCpp20)
{
    EXPECT_TRUE((version{1, 2} <less> version{1, 3} <less> version{2, 0}));
    EXPECT_TRUE((version{1, 2} <is> version{1, 2}));
    auto const even = [](int i) { return i % 2 == 0; };
    EXPECT_TRUE(4 <in> (std::views::iota(1, 9) | std::views::filter(even)));
    EXPECT_TRUE(5 <not_in> (std::views::iota(1, 9) | std::views::filter(even)));
    int const array[] = {1, 2, 3};
    EXPECT_TRUE(2 <in> std::span(array));
    EXPECT_TRUE(u8"b" <in> u8"abc");
}
#endif

}  // namespace
