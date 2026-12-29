#include <kit/tuple.hpp>
#include <kit/types.hpp>

#include <gtest/gtest.h>

#include <tuple>
#include <variant>

using kit::number_list;
using kit::type_at;
using kit::type_list;

namespace {

using mixed = type_list<int, const int, int&, const char&&, int[3], void, int, double(char)>;

// The results are constants, so the compiler makes most of these tests.
static_assert(kit::count_of(mixed{}) == 8 && kit::count_of(type_list<>{}) == 0 && kit::is_empty(type_list<>{}) && !kit::is_empty(mixed{}));
static_assert(std::is_same_v<type_at<0, mixed>, int>);
static_assert(std::is_same_v<type_at<1, mixed>, const int>, "const stays");
static_assert(std::is_same_v<type_at<2, mixed>, int&>, "references stay");
static_assert(std::is_same_v<type_at<3, mixed>, const char&&>);
static_assert(std::is_same_v<type_at<4, mixed>, int[3]>, "arrays stay arrays");
static_assert(std::is_same_v<type_at<5, mixed>, void>);
static_assert(std::is_same_v<kit::first_type<mixed>, int> && std::is_same_v<kit::last_type<mixed>, double(char)>);
static_assert(std::is_same_v<decltype(kit::without_first(type_list<int, char, long>{})), type_list<char, long>>);
static_assert(std::is_same_v<decltype(kit::without_first(type_list<int>{})), type_list<>>);
static_assert(kit::contains<const int>(mixed{}) && !kit::contains<const double>(mixed{}) && !kit::contains<int>(type_list<>{}));
static_assert(kit::position_of<int>(mixed{}) == 0 && kit::position_of<int[3]>(mixed{}) == 4 && kit::position_of<char>(mixed{}) == kit::not_found);
static_assert(kit::times_in<int>(mixed{}) == 2 && kit::times_in<int>(type_list<>{}) == 0);
static_assert(std::is_same_v<decltype(kit::joined()), type_list<>>);
static_assert(std::is_same_v<decltype(kit::joined(type_list<int>{})), type_list<int>>);
static_assert(std::is_same_v<decltype(kit::joined(type_list<int, char>{}, type_list<>{}, type_list<int&>{}, type_list<long>{})), type_list<int, char, int&, long>>);
static_assert(std::is_same_v<kit::transferred<type_list<int, char&>, std::tuple>, std::tuple<int, char&>>);
static_assert(std::is_same_v<kit::parameters_of<std::variant<int, char>>, type_list<int, char>>);
static_assert(std::is_same_v<kit::transferred<kit::parameters_of<std::tuple<int, char>>, kit::tuple>, kit::tuple<int, char>>);

using numbers = number_list<int, 4, -2, 4, 7>;
static_assert(kit::count_of(numbers{}) == 4 && kit::is_empty(number_list<char>{}) && !kit::is_empty(numbers{}));
static_assert(kit::first_number(numbers{}) == 4 && kit::last_number(numbers{}) == 7 && kit::number_at<1>(numbers{}) == -2);
static_assert(kit::contains(numbers{}, 7) && !kit::contains(numbers{}, 5) && !kit::contains(number_list<int>{}, 0));
static_assert(kit::position_of(numbers{}, 4) == 0 && kit::position_of(numbers{}, 7) == 3 && kit::position_of(numbers{}, 1) == kit::not_found);
static_assert(std::is_same_v<decltype(kit::without_first(numbers{})), number_list<int, -2, 4, 7>>);
static_assert(std::is_same_v<decltype(kit::joined(number_list<int, 1>{}, number_list<int>{}, number_list<int, 2, 3>{})), number_list<int, 1, 2, 3>>);
static_assert(std::is_same_v<kit::counting_list<3>, number_list<std::size_t, 0, 1, 2>> && std::is_same_v<kit::counting_list<0>, number_list<std::size_t>>);
template <auto... Values> struct constants {
    static constexpr int sum = (0 + ... + Values);
};
static_assert(kit::transferred_numbers<numbers, constants>::sum == 13);

int chosen(type_list<int>) { return 1; }
int chosen(type_list<const int>) { return 2; }
int chosen(number_list<int, 1>) { return 3; }

TEST(Lists, SelectOverloads)
{
    EXPECT_EQ(chosen(type_list<int>{}), 1);
    EXPECT_EQ(chosen(type_list<const int>{}), 2);
    EXPECT_EQ(chosen(number_list<int, 1>{}), 3);
}

TEST(Lists, OfNumbersAreArrays)
{
    constexpr kit::number_values<numbers> values;
    static_assert(values.size() == 4 && values[3] == 7);
    int sum = 0;
    for (int each : values)
        sum += each;
    EXPECT_EQ(sum, 13);
    constexpr kit::number_values<number_list<int>> nothing;
    static_assert(nothing.size() == 0 && nothing.begin() == nothing.end());
    EXPECT_NE(nothing.data(), nullptr);
}

template <std::size_t... Positions> constexpr auto many_types(std::index_sequence<Positions...>)
{
    return type_list<std::integral_constant<std::size_t, Positions>...>{};
}
TEST(Lists, CanBeLong)
{
    using list = decltype(many_types(std::make_index_sequence<2000>{}));
    EXPECT_EQ((type_at<1999, list>::value), 1999u);
    EXPECT_EQ((kit::position_of<std::integral_constant<std::size_t, 1500>>(list{})), 1500u);
}

} // namespace
