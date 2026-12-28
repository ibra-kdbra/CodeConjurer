// Comparisons: words, chains, further values, sets and the result object.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <opword/opword.hpp>

namespace {

using namespace opword::words;

double const nan = std::numeric_limits<double>::quiet_NaN();

TEST(Comparison, Words)
{
    static_assert(1 <is> 1 && !(1 <is> 2) && 1 <is_not> 2 && !(1 <is_not> 1));
    static_assert(1 <less> 2 && 1 <lt> 2 && 1 <before> 2 && !(2 <less> 2));
    static_assert(2 <less>= 2 && 2 <lt>= 2 && 2 <before>= 2 && !(3 <less>= 2));
    static_assert(2 <more> 1 && 2 <gt> 1 && 2 <after> 1 && !(2 <more> 2));
    static_assert(2 <more>= 2 && 2 <gt>= 2 && 2 <after>= 2 && !(1 <more>= 2));
    static_assert(2 <not_less> 2 && 2 <not_lt> 2 && 2 <not_before> 2 && !(1 <not_less> 2));
    static_assert(3 <not_less>= 2 && !(2 <not_less>= 2));
    static_assert(2 <not_more> 2 && 2 <not_gt> 2 && 2 <not_after> 2 && !(3 <not_more> 2));
    static_assert(1 <not_more>= 2 && !(2 <not_more>= 2));
    static_assert(2 <le> 2 && !(3 <le> 2) && 2 <ge> 2 && !(1 <ge> 2));
    static_assert(3 <not_le> 2 && 1 <not_ge> 2);
}

TEST(Comparison, NegationOfWords)
{
    static_assert(1 <!is> 2 && !(1 <!is> 1));
    static_assert(2 <!less> 2 && 2 <!more> 2);
    static_assert(1 <!is_not> 1);
    static_assert(1 <!!is> 1);
    static_assert(std::is_same_v<decltype(!!is), std::remove_const_t<decltype(is)>>);
    static_assert(std::is_same_v<decltype(!is_not), std::remove_const_t<decltype(is)>>);
    static_assert(std::is_same_v<decltype(!less), std::remove_const_t<decltype(not_less)>>);
}

TEST(Comparison, Table)
{
    int const x = 3;
    std::vector<int> const large{100, 200};
    std::vector<int> const small{1, 3};
    EXPECT_TRUE(x <is> 1 or 3);
    EXPECT_TRUE(x <!less> 5 or 1);
    EXPECT_TRUE(x <!more> 1 or 5);
    EXPECT_TRUE(x <is_not> 3 or 4);
    EXPECT_TRUE(1 <lt> x <lt> 5);
    EXPECT_FALSE(1 <lt> 9 <lt> 5 or 7);
    EXPECT_FALSE(2 <lt> 1 <in> large or small);
    EXPECT_TRUE(0 <lt> 1 <in> large or small);
}

// All operators against the expression written out by hand.
template <class Word, class Plain>
void check_word(Word const& word, Plain plain)
{
    for (int a = -2; a <= 2; ++a) {
        for (int b = -2; b <= 2; ++b) {
            ASSERT_EQ(a <word> b, plain(a, b)) << a << " " << b;
            ASSERT_EQ(a <!word> b, !plain(a, b)) << a << " " << b;
            for (int c = -2; c <= 2; ++c) {
                bool const ab = plain(a, b);
                bool const ac = plain(a, c);
                bool const bc = plain(b, c);
                ASSERT_EQ(a <word> b or c, ab || ac);
                ASSERT_EQ(a <word> b and c, ab && ac);
                ASSERT_EQ(a <!word> b or c, !ab || !ac);
                ASSERT_EQ(a <!word> b and c, !ab && !ac);
                ASSERT_EQ(a <word> one_of(b, c), ab || ac);
                ASSERT_EQ(a <word> any_of(b, c), ab || ac);
                ASSERT_EQ(a <word> all_of(b, c), ab && ac);
                ASSERT_EQ(a <word> none_of(b, c), !(ab || ac));
                ASSERT_EQ(a <!word> one_of(b, c), !ab || !ac);
                ASSERT_EQ(one_of(a, b) <word> c, ac || bc);
                ASSERT_EQ(all_of(a, b) <word> c, ac && bc);
                ASSERT_EQ(a <word> b <word> c, ab && bc);
                ASSERT_EQ(a <word> b <!word> c, ab && !bc);
                ASSERT_EQ(a <lt> b <word> c, a < b && bc);
                auto const stored = a <word> b;
                ASSERT_EQ(stored or c, ab || ac);
                ASSERT_EQ(stored and c, ab && ac);
                ASSERT_EQ(stored <word> c, ab && bc);
                for (int d = -2; d <= 2; ++d) {
                    bool const bd = plain(b, d);
                    ASSERT_EQ(a <word> b <word> c or d, ab && (bc || bd));
                    ASSERT_EQ(a <word> b <word> c and d, ab && bc && bd);
                    ASSERT_EQ(a <word> b or c or d, ab || ac || plain(a, d));
                    ASSERT_EQ((a <word> b or c) and d, (ab || ac) && plain(a, d));
                    ASSERT_EQ(a <word> b and c <word> d, ab && plain(c, d));
                    ASSERT_EQ(a <word> b or c <word> d, ab || plain(c, d));
                }
            }
        }
    }
}

TEST(Comparison, AgreesWithPlainCpp)
{
    check_word(is, [](int a, int b) { return a == b; });
    check_word(is_not, [](int a, int b) { return a != b; });
    check_word(less, [](int a, int b) { return a < b; });
    check_word(not_less, [](int a, int b) { return !(a < b); });
    check_word(more, [](int a, int b) { return a > b; });
    check_word(not_more, [](int a, int b) { return !(a > b); });
    check_word(le, [](int a, int b) { return a <= b; });
    check_word(ge, [](int a, int b) { return a >= b; });
}

TEST(Comparison, OrEqualWithFurtherValuesAndChains)
{
    static_assert(3 <less>= 2 or 3);
    static_assert(!(3 <less>= 2 or 1));
    static_assert(1 <lt>= 1 <lt>= 2);
    static_assert(1 <lt>= 1 <lt> 5 <gt>= 5);
    static_assert(3 <less>= all_of(3, 4));
}

TEST(Comparison, OtherWordsInChains)
{
    std::vector<std::string> const words{"seven", "eight"};
    EXPECT_TRUE('e' <in> "seven" <in> words);
    EXPECT_FALSE('x' <in> "seven" <in> words);
    EXPECT_TRUE(1.0 <near> 1.0001 <lt> 2);
    EXPECT_TRUE(0 <lt> 100 <near> 100.05 or 7.0);
    EXPECT_TRUE(0 <lt> 7 <is> 7 <is_not> 8);
}

// ---------------------------------------------------------------------------------------------------------------------
// The result

TEST(TruthOfAResult, IsATruthValue)
{
    int const x = 3;
    bool b = x <is> 3;
    EXPECT_TRUE(b);
    b = x <is> 4;
    EXPECT_FALSE(b);
    EXPECT_FALSE(!(x <is> 3));
    EXPECT_EQ((x <is> 3) ? 1 : 2, 1);
    int count = 0;
    if (x <is> 3)
        ++count;
    while (count <lt> 5)
        ++count;
    EXPECT_EQ(count, 5);
    auto const returned = [&]() -> bool { return x <is> 3; };
    EXPECT_TRUE(returned());
    std::function<bool(int)> const as_function = [](int v) { return v <lt> 2; };
    EXPECT_TRUE(as_function(1));
    static_assert(std::is_convertible_v<decltype(x <is> 3), bool>);
    static_assert(!std::is_convertible_v<decltype(x <is> 3), int>);
    static_assert(!std::is_convertible_v<decltype(x <is> 3), double>);
}

TEST(TruthOfAResult, InAlgorithms)
{
    std::vector<int> const v{1, 2, 3, 4, 5};
    EXPECT_EQ(std::count_if(v.begin(), v.end(), [](int i) { return 1 <lt> i <lt> 5; }), 3);
    EXPECT_EQ(std::count_if(v.begin(), v.end(), [](int i) { return i <is> one_of(1, 5, 9); }), 2);
}

TEST(TruthOfAResult, EqualToTruthValues)
{
    int const x = 3;
    EXPECT_EQ(x <is> 3, true);
    EXPECT_EQ(true, x <is> 3);
    EXPECT_NE(x <is> 3, false);
    EXPECT_NE(false, x <is> 3);
    EXPECT_EQ(x <is> 4, false);
    EXPECT_EQ(x <is> 3, x <lt> 4);
    EXPECT_NE(x <is> 3, x <gt> 4);
    EXPECT_EQ(x <is> 3, std::true_type());
    static_assert((3 <is> 3) == true);
}

TEST(TruthOfAResult, Output)
{
    std::ostringstream out;
    out << (3 <is> 3) << (3 <is> 4) << std::boolalpha << ' ' << (3 <is> 3) << ' ' << (3 <is> 4 or 5);
    EXPECT_EQ(out.str(), "10 true false");
}

TEST(TruthOfAResult, OrdinaryAndOrWithConditions)
{
    struct node {
        int size;
    };
    node const* p = nullptr;
    EXPECT_FALSE(p <is_not> nullptr and p->size > 3);
    EXPECT_TRUE(p <is> nullptr or p->size > 3);
    EXPECT_FALSE(p <is_not> nullptr and p->size <gt> 3);
    EXPECT_TRUE(p <is> nullptr or p->size <gt> 3);
    node const n{4};
    p = &n;
    EXPECT_TRUE(p <is_not> nullptr and p->size > 3);
    EXPECT_TRUE(1 == 1 and 3 <is> 3);

    int calls = 0;
    auto const called = [&](bool answer) { return ++calls, answer; };
    EXPECT_TRUE(3 <is> 3 or called(true));
    EXPECT_FALSE(3 <is> 4 and called(true));
    EXPECT_EQ(calls, 0);
    EXPECT_TRUE(3 <is> 4 or called(true));
    EXPECT_FALSE(3 <is> 3 and called(false));
    EXPECT_EQ(calls, 2);
}

TEST(TruthOfAResult, BoolOnTheRightIsACondition)
{
    bool const flag = false, a = true, b = true;
    EXPECT_TRUE(flag <is> a or b);  // (flag <is> a) or b
    EXPECT_FALSE(flag <is> one_of(a, b));
    std::vector<bool> const bits{true, false};
    std::vector<bool> changeable{true, false};
    EXPECT_TRUE(3 <is> 4 or bits[0]);
    EXPECT_TRUE(3 <is> 4 or changeable[0]);
    EXPECT_FALSE(3 <is> 4 or changeable[1]);
}

TEST(TruthOfAResult, ObjectsThatStandForABoolAreConditionsToo)
{
    // As further values these would be compared: 1 is equal to true, so the results would be the wrong way round.
    std::atomic<bool> yes{true}, no{false};
    EXPECT_TRUE(3 <is> 4 or yes);
    EXPECT_FALSE(3 <is> 4 or no);
    EXPECT_FALSE(1 <is> 1 and no);
    EXPECT_FALSE(0 <is> 4 or no);
    std::bitset<2> bits(2);
    EXPECT_TRUE(3 <is> 4 or bits[1]);
    EXPECT_FALSE(0 <is> 4 or bits[0]);
    bool volatile changing = true;
    EXPECT_TRUE(3 <is> 4 or changing);
    EXPECT_TRUE((3 <is> 3) == changing);
    EXPECT_TRUE((3 <is> 3) == yes);
    EXPECT_TRUE(no != (3 <is> 3));
    EXPECT_TRUE(3 <is> 4 or std::true_type());
    static_assert(!opword::is_truth<int>::value && !opword::is_truth<std::optional<bool>>::value);
    static_assert(!opword::is_truth<std::atomic<int>>::value && !opword::is_truth<std::vector<bool>>::value);
}

TEST(TruthOfAResult, TheDocumentedPitfall)
{
    int const x = 7, y = 7;
    EXPECT_TRUE(x <is> 0 or y <is> 1 or 2);  // (x <is> 0 or y <is> 1) is a bool, so 2 is a condition that is true
    EXPECT_FALSE(x <is> 0 or (y <is> 1 or 2));
    EXPECT_FALSE(x <is> 0 or y <is> one_of(1, 2));
}

TEST(TruthOfAResult, CanBeStoredCopiedAndAssigned)
{
    auto result = std::string("a long text that does not fit into a small buffer") <is> std::string("b");
    EXPECT_FALSE(result);
    EXPECT_TRUE(result or std::string("a long text that does not fit into a small buffer"));
    auto const copy = result;
    result = std::string("c") <is> std::string("c");
    EXPECT_TRUE(result);
    EXPECT_FALSE(copy);
    EXPECT_TRUE(copy or "a long text that does not fit into a small buffer");

    constexpr auto constant = 1 <lt> 2;
    constexpr auto other = 5 <lt> 2;
    static_assert(constant && !(constant && other) && (constant || other));
    static_assert(constant and 3);
    static_assert(!(other or 4));
    static_assert(constant <lt> 3);

    int x = 3;
    auto const refers = x <is> 4;
    x = 5;
    EXPECT_TRUE(refers or 5);  // named operands are referred to
}

TEST(TruthOfAResult, TemporaryArraysAndMoveOnlyOperands)
{
    using three = int[3];
    auto const result = 5 <in> three{1, 2, 3};
    EXPECT_FALSE(result);
    EXPECT_TRUE((result or three{4, 5, 6}));
    using three_constants = int const[3];
    auto const of_constants = 5 <in> three_constants{1, 2, 3};
    EXPECT_FALSE(of_constants);
    EXPECT_TRUE((5 <in> any_of(three_constants{1, 2, 3}, three_constants{4, 5, 6})));
    auto const pointer = std::make_unique<int>(3) <is_not> nullptr;
    EXPECT_TRUE(pointer);
    EXPECT_TRUE(std::make_unique<int>(3) <is_not> nullptr <is> nullptr);
}

TEST(TruthOfAResult, OperandsAreEvaluatedOnce)
{
    int calls = 0;
    auto const next = [&](int v) { return ++calls, v; };
    EXPECT_TRUE(next(1) <lt> next(2) <lt> next(3));
    EXPECT_EQ(calls, 3);
    calls = 0;
    EXPECT_FALSE(next(3) <lt> next(2) <lt> next(3));
    EXPECT_EQ(calls, 3);
    calls = 0;
    EXPECT_TRUE(next(5) <is> next(1) or next(5) or next(7));
    EXPECT_EQ(calls, 4);
}

struct counted {
    static inline int copies = 0;
    int value;
    explicit counted(int v) : value(v) {}
    counted(counted const& o) : value(o.value) { ++copies; }
    counted(counted&& o) noexcept : value(o.value) {}
    counted& operator=(counted const&) = default;
    friend bool operator==(counted const& a, counted const& b) { return a.value == b.value; }
    friend bool operator<(counted const& a, counted const& b) { return a.value < b.value; }
};

TEST(TruthOfAResult, NothingIsCopied)
{
    counted::copies = 0;
    counted const a(1), b(2);
    EXPECT_TRUE(a <lt> b);
    EXPECT_TRUE(a <lt> counted(3) <lt> counted(4));
    EXPECT_TRUE(counted(1) <is> b or counted(1));
    EXPECT_TRUE(counted(1) <is> one_of(b, counted(1)));
    EXPECT_EQ(counted::copies, 0);
}

// ---------------------------------------------------------------------------------------------------------------------
// What is compared

template <class A, class B>
void check_integers(A a, B b)
{
    __extension__ typedef __int128 wide;
    wide const x = static_cast<wide>(a);
    wide const y = static_cast<wide>(b);
    ASSERT_EQ(a <is> b, x == y) << +a << " " << +b;
    ASSERT_EQ(a <lt> b, x < y) << +a << " " << +b;
    ASSERT_EQ(a <gt> b, x > y) << +a << " " << +b;
    ASSERT_EQ(a <le> b, x <= y) << +a << " " << +b;
    ASSERT_EQ(a <ge> b, x >= y) << +a << " " << +b;
    ASSERT_EQ(a <lt>= b, x <= y) << +a << " " << +b;
    ASSERT_EQ(a <gt>= b, x >= y) << +a << " " << +b;
}

template <class A, class B>
void check_integer_types()
{
    A const left[] = {0, 1, 127, static_cast<A>(-1), std::numeric_limits<A>::min(), std::numeric_limits<A>::max()};
    B const right[] = {0, 1, 127, static_cast<B>(-1), std::numeric_limits<B>::min(), std::numeric_limits<B>::max()};
    for (A const a : left)
        for (B const b : right)
            check_integers(a, b);
}

template <class A>
void check_against_all_integers()
{
    check_integer_types<A, char>();
    check_integer_types<A, signed char>();
    check_integer_types<A, unsigned short>();
    check_integer_types<A, int>();
    check_integer_types<A, unsigned>();
    check_integer_types<A, long>();
    check_integer_types<A, unsigned long long>();
}

TEST(ComparedValues, IntegersByValue)
{
    static_assert(-1 <lt> 1u);
    static_assert(-1 <is_not> 4294967295u);
    static_assert(true <is> 1 && 'a' <is> 97);
    check_against_all_integers<char>();
    check_against_all_integers<signed char>();
    check_against_all_integers<unsigned short>();
    check_against_all_integers<int>();
    check_against_all_integers<unsigned>();
    check_against_all_integers<long>();
    check_against_all_integers<unsigned long long>();
}

enum plain_enum { minus_one = -1, seven = 7 };
enum class scoped_enum { a, b };

TEST(ComparedValues, Enumerations)
{
    static_assert(seven <is> 7 && minus_one <lt> 0u && !(minus_one <is> 4294967295u));
    static_assert(seven <is> seven && scoped_enum::a <lt> scoped_enum::b);
}

TEST(ComparedValues, IntegerAndFloatingPoint)
{
    static_assert(1 <is> 1.0 && 1 <lt> 1.5 && 2.5F <gt> 2);
}

TEST(ComparedValues, Texts)
{
    char buffer[] = "abc";
    char const* const pointer = buffer;
    std::string const string = "abc";
    std::string_view const view = string;
    EXPECT_TRUE(pointer <is> "abc");
    EXPECT_TRUE("abc" <is> pointer);
    EXPECT_TRUE(buffer <is> "abc" and pointer <is> buffer);
    EXPECT_TRUE(string <is> "abc" and view <is> buffer and view <is> string and "abc" <is> view);
    EXPECT_TRUE("abc" <lt> "abd" <lt> "b");
    EXPECT_TRUE("abcd" <is_not> "abc");
    EXPECT_TRUE(pointer <is> "x" or "abc");
    EXPECT_TRUE(pointer <is> one_of("x", string));
    EXPECT_TRUE(L"abc" <is> std::wstring(L"abc"));
    static_assert("abc" <is> "abc");
    static_assert("ab" <lt> "abc");
    static_assert("abc" <gt>= "abc");

    char const no_end[3] = {'a', 'b', 'c'};
    EXPECT_TRUE(no_end <is> "abc");
    EXPECT_TRUE(string <is> no_end);
    EXPECT_TRUE("a\0b" <is> "a");
    EXPECT_FALSE(std::string("a\0b", 3) <is> "a");
}

TEST(ComparedValues, NullPointersToCharacters)
{
    char const* const none = nullptr;
    char const* const also_none = nullptr;
    EXPECT_TRUE(none <is> nullptr);
    EXPECT_TRUE(none <is> also_none);
    EXPECT_FALSE(none <is> "");
    EXPECT_FALSE(std::string() <is> none);
    EXPECT_TRUE(none <lt> "");
    EXPECT_FALSE(none <lt> also_none);
}

TEST(ComparedValues, OtherPointers)
{
    int const values[] = {1, 1};
    int const* const first = values;
    int const* const second = values + 1;
    EXPECT_FALSE(first <is> second);
    EXPECT_TRUE(first <lt> second);
    EXPECT_TRUE(first <is> values);
    EXPECT_TRUE(first <is_not> nullptr);
    std::unique_ptr<int> const empty;
    EXPECT_TRUE(empty <is> nullptr);
}

struct only_equal {
    int value;
    friend bool operator==(only_equal a, only_equal b) { return a.value == b.value; }
};
struct only_less {
    int value;
    friend bool operator<(only_less a, only_less b) { return a.value < b.value; }
};

TEST(ComparedValues, AWordNeedsOnlyItsOperator)
{
    EXPECT_TRUE(only_equal{1} <is> only_equal{1});
    EXPECT_TRUE(only_equal{1} <is_not> only_equal{2});
    EXPECT_TRUE(only_less{1} <lt> only_less{2});
    EXPECT_TRUE(only_less{2} <not_lt> only_less{2});
    EXPECT_TRUE(std::optional<int>(3) <is> 3);
    EXPECT_TRUE(std::vector<int>({1, 2}) <lt> std::vector<int>({1, 3}));
}

TEST(ComparedValues, NotANumber)
{
    EXPECT_FALSE(nan <is> nan);
    EXPECT_FALSE(nan <lt> 1.0 or nan);
    EXPECT_FALSE(nan <gt> 1.0);
    EXPECT_FALSE(nan <le> 1.0);
    EXPECT_FALSE(1.0 <ge> nan);
    EXPECT_FALSE(1.0 <lt>= nan);
    EXPECT_TRUE(nan <is_not> nan);
    EXPECT_TRUE(nan <not_less> 1.0);
    EXPECT_TRUE(nan <not_more> 1.0);
    EXPECT_TRUE(nan <!less>= 1.0);
    EXPECT_TRUE(nan <not_le> 1.0);
}

TEST(ValueSets, KeepTemporariesAndReferToNamedObjects)
{
    int changing = 1;
    auto const set = one_of(std::string("a long text that does not fit into a small buffer"), "b");
    auto const numbers = one_of(changing, 2);
    EXPECT_TRUE("a long text that does not fit into a small buffer" <is> set);
    EXPECT_TRUE("b" <is> set);
    changing = 9;
    EXPECT_TRUE(9 <is> numbers);
    EXPECT_TRUE(2 <is> numbers);
    EXPECT_FALSE(1 <is> numbers);
    EXPECT_FALSE(1 <is> one_of());
    EXPECT_TRUE(1 <is> all_of());
    EXPECT_TRUE(one_of(1, 5) <is> one_of(5, 6));
    EXPECT_TRUE(3 <is> 1 or one_of(2, 3));
}

TEST(ValueSets, AreNotConfusedWithTheAlgorithms)
{
    // Argument-dependent lookup would find std::any_of for three arguments of the same type.
    std::vector<int> const a{1}, b{2}, c{3};
    EXPECT_TRUE(3 <in> any_of(a, b, c));
    EXPECT_FALSE(3 <in> all_of(a, b, c));
    EXPECT_TRUE(b <is> any_of(a, b, c));
}

}  // namespace
