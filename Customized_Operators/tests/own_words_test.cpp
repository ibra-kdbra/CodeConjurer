// Own words: all shapes, grouping, data in the word, kinds of operands, several namespaces.
#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

#include <opword/opword.hpp>

namespace {

using namespace opword;

// ---------------------------------------------------------------------------------------------------------------------
// The example of the documentation

inline constexpr auto gcd = define<struct gcd, star>([](auto a, auto b) { return std::gcd(a, b); });

TEST(OwnWords, SimpleWord)
{
    static_assert(6 *gcd* 4 == 2);
    EXPECT_EQ(6 *gcd* 4, 2);
    EXPECT_EQ(12L *gcd* 8 *gcd* 6, 2);
    static_assert(std::is_same_v<decltype(6L *gcd* 4), long>);
}

// ---------------------------------------------------------------------------------------------------------------------
// All thirteen shapes with operands of two types. The function writes down what it got and in which order.

struct note {
    std::string text;
};

inline constexpr auto noted = define<struct noted, star, slash, percent, plus, minus, shift, angle, angle_equal, arrow,
                                     back_arrow, ampersand, caret, bar>(
    [](int a, std::string const& b) { return note{std::to_string(a) + "," + b}; });

inline constexpr auto shape_name =
    define<struct shape_name>(on<star>([](int, char) { return "star"; }), on<slash>([](int, char) { return "slash"; }),
                              on<percent>([](int, char) { return "percent"; }), on<plus>([](int, char) { return "plus"; }),
                              on<minus>([](int, char) { return "minus"; }), on<shift>([](int, char) { return "shift"; }),
                              on<angle>([](int, char) { return "angle"; }),
                              on<angle_equal>([](int, char) { return "angle_equal"; }),
                              on<arrow>([](int, char) { return "arrow"; }),
                              on<back_arrow>([](int, char) { return "back_arrow"; }),
                              on<ampersand>([](int, char) { return "ampersand"; }),
                              on<caret>([](int, char) { return "caret"; }), on<bar>([](int, char) { return "bar"; }));

TEST(OwnWords, EveryShapeGetsTheLeftOperandFirst)
{
    std::string const s = "s";
    EXPECT_EQ((1 *noted* s).text, "1,s");
    EXPECT_EQ((1 /noted/ s).text, "1,s");
    EXPECT_EQ((1 %noted% s).text, "1,s");
    EXPECT_EQ((1 +noted+ s).text, "1,s");
    EXPECT_EQ((1 -noted- s).text, "1,s");
    EXPECT_EQ((1 <<noted>> s).text, "1,s");
    EXPECT_EQ((1 <noted> s).text, "1,s");
    EXPECT_EQ((1 <noted>= s).text, "1,s");
    EXPECT_EQ((1 -noted> s).text, "1,s");
    EXPECT_EQ((1 <noted- s).text, "1,s");
    EXPECT_EQ((1 &noted& s).text, "1,s");
    EXPECT_EQ((1 ^noted^ s).text, "1,s");
    EXPECT_EQ((1 |noted| s).text, "1,s");
}

TEST(OwnWords, OneWordWithADifferentFunctionPerShape)
{
    EXPECT_STREQ(1 *shape_name* 'a', "star");
    EXPECT_STREQ(1 /shape_name/ 'a', "slash");
    EXPECT_STREQ(1 %shape_name% 'a', "percent");
    EXPECT_STREQ(1 +shape_name+ 'a', "plus");
    EXPECT_STREQ(1 -shape_name- 'a', "minus");
    EXPECT_STREQ(1 <<shape_name>> 'a', "shift");
    EXPECT_STREQ((1 <shape_name> 'a'), "angle");
    EXPECT_STREQ((1 <shape_name>= 'a'), "angle_equal");
    EXPECT_STREQ((1 -shape_name> 'a'), "arrow");
    EXPECT_STREQ((1 <shape_name- 'a'), "back_arrow");
    EXPECT_STREQ((1 &shape_name& 'a'), "ampersand");
    EXPECT_STREQ((1 ^shape_name^ 'a'), "caret");
    EXPECT_STREQ((1 |shape_name| 'a'), "bar");
}

// ---------------------------------------------------------------------------------------------------------------------
// Grouping. A term writes down how it was combined.

struct term {
    std::string text;
};
term operator+(term const& a, term const& b) { return {"(" + a.text + "+" + b.text + ")"}; }
term operator*(term const& a, term const& b) { return {"(" + a.text + "*" + b.text + ")"}; }
term operator!(term const& a) { return {"!" + a.text}; }
term operator-(term const& a) { return {"-" + a.text}; }
term operator~(term const& a) { return {"~" + a.text}; }

inline constexpr auto x = define<struct x, star, slash, percent, plus, minus, shift, angle, angle_equal, arrow,
                                 back_arrow, ampersand, caret, bar>(
    [](term const& a, term const& b) { return term{"[" + a.text + "?" + b.text + "]"}; });

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wparentheses"  // the point of this test is grouping without parentheses
#endif

TEST(OwnWords, GroupingWithAddition)
{
    term const a{"a"}, b{"b"}, c{"c"}, d{"d"};
    std::string const inner = "((a+[b?c])+d)";
    std::string const left = "([(a+b)?c]+d)";
    std::string const outer = "[(a+b)?(c+d)]";
    EXPECT_EQ((a + b *x* c + d).text, inner);
    EXPECT_EQ((a + b /x/ c + d).text, inner);
    EXPECT_EQ((a + b %x% c + d).text, inner);
    EXPECT_EQ((a + b +x+ c + d).text, left);
    EXPECT_EQ((a + b -x- c + d).text, left);
    EXPECT_EQ((a + b <<x>> c + d).text, outer);
    EXPECT_EQ((a + b <x> c + d).text, outer);
    EXPECT_EQ((a + b <x>= c + d).text, outer);
    EXPECT_EQ((a + b -x> c + d).text, outer);
    EXPECT_EQ((a + b <x- (c + d)).text, outer);
    EXPECT_EQ((a + b &x& c + d).text, outer);
    EXPECT_EQ((a + b ^x^ c + d).text, outer);
    EXPECT_EQ((a + b |x| c + d).text, outer);
}

TEST(OwnWords, GroupingWithMultiplication)
{
    term const a{"a"}, b{"b"}, c{"c"}, d{"d"};
    std::string const left = "([(a*b)?c]*d)";
    std::string const outer = "[(a*b)?(c*d)]";
    EXPECT_EQ((a * b *x* c * d).text, left);
    EXPECT_EQ((a * b /x/ c * d).text, left);
    EXPECT_EQ((a * b %x% c * d).text, left);
    EXPECT_EQ((a * b +x+ c * d).text, outer);
    EXPECT_EQ((a * b -x- c * d).text, outer);
    EXPECT_EQ((a * b <<x>> c * d).text, outer);
    EXPECT_EQ((a * b <x> c * d).text, outer);
    EXPECT_EQ((a * b <x>= c * d).text, outer);
    EXPECT_EQ((a * b -x> c * d).text, outer);
    EXPECT_EQ((a * b <x- c * d).text, outer);
    EXPECT_EQ((a * b &x& c * d).text, outer);
    EXPECT_EQ((a * b ^x^ c * d).text, outer);
    EXPECT_EQ((a * b |x| c * d).text, outer);
}

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

TEST(OwnWords, AllShapesGroupFromTheLeft)
{
    term const a{"a"}, b{"b"}, c{"c"};
    std::string const expected = "[[a?b]?c]";
    EXPECT_EQ((a *x* b *x* c).text, expected);
    EXPECT_EQ((a /x/ b /x/ c).text, expected);
    EXPECT_EQ((a %x% b %x% c).text, expected);
    EXPECT_EQ((a +x+ b +x+ c).text, expected);
    EXPECT_EQ((a -x- b -x- c).text, expected);
    EXPECT_EQ((a <<x>> b <<x>> c).text, expected);
    EXPECT_EQ((a <x> b <x> c).text, expected);
    EXPECT_EQ((a <x>= b <x>= c).text, expected);
    EXPECT_EQ((a <x- b <x- c).text, expected);
    EXPECT_EQ((a &x& b &x& c).text, expected);
    EXPECT_EQ((a ^x^ b ^x^ c).text, expected);
    EXPECT_EQ((a |x| b |x| c).text, expected);
    EXPECT_EQ(((a -x> b) -x> c).text, expected);  // needs parentheses: C++ reads b - x first
}

TEST(OwnWords, SignsInFrontBelongToTheLeftOperand)
{
    term const a{"a"}, b{"b"};
    EXPECT_EQ((-a <x> b).text, "[-a?b]");
    EXPECT_EQ((~a <x> b).text, "[~a?b]");
    EXPECT_EQ(((!a) <x> b).text, "[!a?b]");
    EXPECT_EQ((-a *x* -b).text, "[-a?-b]");
}

// ---------------------------------------------------------------------------------------------------------------------
// Data in the word

inline constexpr auto scaled =
    define<struct scaled, star, angle>([](auto a, auto b, auto const& word) { return a * b * word.data(); });

inline constexpr auto between_signs = define<struct between_signs, star>([](int a, int b, auto const& word) {
    auto const [first, second] = word.data();
    return std::to_string(a) + first + std::to_string(b) + second;
});

// Without data one function is used, with data the other one.
inline constexpr auto rounded = define<struct rounded, slash>(
    [](int a, int b, auto const&... word) {
        if constexpr (sizeof...(word) == 0)
            return a / b;
        else
            return (a / b) - (a / b) % (word.data(), ...);
    });

struct with_word_only {
    template <class Word, class = decltype(std::declval<Word const&>().definition())>
    constexpr int operator()(int a, int b, Word const&) const
    {
        return a * 100 + b;
    }
};

TEST(OwnWords, DataReachesTheFunction)
{
    static_assert(2 *scaled(3)* 4 == 24);
    EXPECT_EQ(2 *scaled(3)* 4, 24);
    EXPECT_DOUBLE_EQ(2 *scaled(0.5)* 4, 4.0);
    EXPECT_EQ((2 <scaled(10)> 4), 80);
    EXPECT_EQ(1 *between_signs(std::string("+"), "=")* 2, "1+2=");
    int const factor = 7;
    auto const by_seven = scaled(factor);  // a word with data can be stored
    EXPECT_EQ(1 *by_seven* 2, 14);
    EXPECT_EQ(17 /rounded(4)/ 2, 8);
}

TEST(OwnWords, FunctionMayTakeTheWordWithoutData)
{
    constexpr auto digits = define<struct digits, bar>(with_word_only{});
    static_assert((1 |digits| 2) == 102);
    EXPECT_EQ((1 |digits| 2), 102);
}

// ---------------------------------------------------------------------------------------------------------------------
// Several functions for one word

inline constexpr auto joined = define<struct joined>(on<plus>([](int a, int b) { return a * 10 + b; }),
                                                     on<plus>([](std::string a, std::string const& b) { return a + b; }),
                                                     on<star>([](std::string const& a, int n) {
                                                         std::string all;
                                                         for (int i = 0; i < n; ++i)
                                                             all += a;
                                                         return all;
                                                     }));

int free_function(int a, int b) { return a - b; }

TEST(OwnWords, SeveralFunctionsForOneWord)
{
    EXPECT_EQ(1 +joined+ 2, 12);
    EXPECT_EQ(std::string("a") +joined+ "b", "ab");
    EXPECT_EQ(std::string("ab") *joined* 3, "ababab");
    auto const by_name = define<struct by_name, minus>(free_function);
    EXPECT_EQ(5 -by_name- 2, 3);
    auto const by_pointer = define<struct by_pointer, minus>(&free_function);
    EXPECT_EQ(5 -by_pointer- 2, 3);
    auto const by_object = define<struct by_object, minus>(std::function<int(int, int)>(free_function));
    EXPECT_EQ(5 -by_object- 2, 3);
}

// ---------------------------------------------------------------------------------------------------------------------
// The kind of the operands

inline constexpr auto larger = define<struct larger, angle>([](auto& a, auto& b) -> auto& { return a < b ? b : a; });

struct counted {
    static inline int copies = 0;
    static inline int moves = 0;
    counted() = default;
    counted(counted const&) { ++copies; }
    counted(counted&&) noexcept { ++moves; }
    counted& operator=(counted const&) = default;
};

template <class T>
constexpr char const* kind() noexcept
{
    if constexpr (std::is_lvalue_reference_v<T>)
        return std::is_const_v<std::remove_reference_t<T>> ? "constant" : "named";
    else
        return "temporary";
}
inline constexpr auto kinds = define<struct kinds, star, back_arrow>(
    [](auto&& a, auto&& b) { return std::string(kind<decltype(a)>()) + "," + kind<decltype(b)>(); });

TEST(OwnWords, ReferencesComeBack)
{
    int a = 1;
    int b = 2;
    (a <larger> b) = 0;
    EXPECT_EQ(a, 1);
    EXPECT_EQ(b, 0);
    (a <larger> b) = 5;
    EXPECT_EQ(a, 5);
    static_assert(std::is_same_v<decltype(a <larger> b), int&>);
    int const c = 9;
    static_assert(std::is_same_v<decltype(c <larger> c), int const&>);
}

TEST(OwnWords, OperandsKeepTheirKindAndAreNotCopied)
{
    counted::copies = counted::moves = 0;
    counted named;
    counted const constant;
    EXPECT_EQ(named *kinds* constant, "named,constant");
    EXPECT_EQ(counted() *kinds* named, "temporary,named");
    EXPECT_EQ(constant *kinds* counted(), "constant,temporary");
    EXPECT_EQ((named <kinds- counted()), "named,temporary");
    EXPECT_EQ(counted::copies, 0);
    EXPECT_EQ(counted::moves, 0);
}

TEST(OwnWords, MoveOnlyOperandsAndResults)
{
    auto const sum = define<struct sum, plus>([](std::unique_ptr<int> a, std::unique_ptr<long> b) {
        return std::make_unique<long>(*a + *b);
    });
    auto left = std::make_unique<int>(3);
    auto const total = std::move(left) +sum+ std::make_unique<long>(4);
    EXPECT_EQ(*total, 7);
    EXPECT_EQ(left, nullptr);
}

// ---------------------------------------------------------------------------------------------------------------------
// noexcept and exceptions

TEST(OwnWords, NoexceptFollowsTheFunction)
{
    constexpr auto quiet = define<struct quiet, star, back_arrow>([](int a, int b) noexcept { return a + b; });
    constexpr auto loud = define<struct loud, star, back_arrow>([](int a, int b) { return a + b; });
    static_assert(noexcept(1 *quiet* 2));
    static_assert(!noexcept(1 *loud* 2));
    static_assert(noexcept(1 <quiet- 2));
    static_assert(!noexcept(1 <loud- 2));
    static_assert(noexcept(1 <opword::is> 2));
    static_assert(noexcept(1 <opword::lt> 2 <opword::lt> 3));
    static_assert(noexcept(1 /opword::over/ 2));
    static_assert(!noexcept(1 /opword::mod/ 2));
    EXPECT_EQ(1 *quiet* 2 + 1 *loud* 2, 6);
}

TEST(OwnWords, ExceptionsPassThrough)
{
    auto const fails = define<struct fails, star>([](int, int) -> int { throw std::out_of_range("from the function"); });
    EXPECT_THROW(static_cast<void>(1 *fails* 2), std::out_of_range);
}

// ---------------------------------------------------------------------------------------------------------------------
// Namespaces and templates

}  // namespace

namespace elsewhere {

struct own {
    int value;
};
own operator/(own a, own b) { return {a.value / b.value}; }
own operator*(own a, own b) { return {a.value * b.value}; }
own operator<(own a, own b) { return {a.value < b.value}; }
own operator>(own a, own b) { return {a.value > b.value}; }
own operator|(own a, own b) { return {a.value | b.value}; }

int with_own_operators()
{
    own const quotient = own{8} / own{2};
    using namespace opword::words;
    return quotient.value + 17 /mod/ 5 + (3 <is> 3 ? 100 : 0) + 6 *gcd* 4 +
           (match(2) |when| 2 |then| [] { return 1000; } |otherwise| [] { return 0; });
}

// Operators without any constraint are the hardest neighbours.
namespace greedy {
struct anything {};
template <class A, class B>
anything operator/(A const&, B const&)
{
    return {};
}
template <class A, class B>
anything operator<(A, B)
{
    return {};
}
template <class A, class B>
anything operator>(A const&, B const&)
{
    return {};
}
template <class A, class B>
anything operator|(A const&, B const&)
{
    return {};
}

int with_greedy_operators()
{
    using namespace opword::words;
    int seventeen = 17;
    return seventeen /mod/ 5 + (seventeen <is> 17 or 3 ? 10 : 0) + (1 <lt> 2 <lt> seventeen ? 100 : 0) +
           (match(seventeen) |when| 17 |then| [] { return 1000; } |otherwise| [] { return 0; });
}
}  // namespace greedy

template <class A, class B>
auto dependent(A a, B b)
{
    using opword::less;
    using opword::mod;
    return (a /mod/ b) + (a *gcd* b) + (a <less> b ? 1 : 0);
}

}  // namespace elsewhere

namespace {

TEST(OwnWords, WorkInNamespacesWithOwnOperators)
{
    EXPECT_EQ(elsewhere::with_own_operators(), 4 + 2 + 100 + 2 + 1000);
    EXPECT_EQ(elsewhere::greedy::with_greedy_operators(), 2 + 10 + 100 + 1000);
}

TEST(OwnWords, WorkWithDependentTypes)
{
    EXPECT_EQ(elsewhere::dependent(4, 6), 4 + 2 + 1);
    EXPECT_EQ(elsewhere::dependent(9L, 6), 3 + 3 + 0);
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Words that exist already, for own types

namespace big {

struct number {
    long value;
    explicit number(long v) : value(v) {}
};

number infix(opword::slash, decltype(opword::mod), number const& a, number const& b)
{
    return number(a.value - a.value / b.value * b.value);
}
bool infix(opword::angle, decltype(opword::is), number const& a, number const& b) { return a.value == b.value; }
bool infix(opword::angle, decltype(opword::less), number const& a, number const& b) { return a.value < b.value; }
bool infix(opword::angle_equal, decltype(opword::less), number const& a, number const& b)
{
    return a.value <= b.value;
}
bool infix(opword::angle, decltype(opword::near) const& word, number const& a, number const& b)
{
    return static_cast<double>(a.value) <opword::near(word.data().relative)> static_cast<double>(b.value);
}
bool infix(opword::angle, decltype(opword::in), int digit, number const& a)
{
    return std::to_string(a.value).find(static_cast<char>('0' + digit)) != std::string::npos;
}

// A word without any function gets all of its meaning this way.
inline constexpr auto dot = opword::define<struct dot>();
long infix(opword::star, decltype(dot), number const& a, number const& b) { return a.value * b.value; }
long infix(opword::caret, decltype(dot), number const& a, number const& b) { return a.value ^ b.value; }

}  // namespace big

namespace {

TEST(OwnWords, ReadyMadeWordsWithOwnTypes)
{
    using namespace opword::words;
    big::number const a(17), b(5);
    EXPECT_EQ((a /mod/ b).value, 2);
    EXPECT_TRUE(a <is> a);
    EXPECT_FALSE(a <is> b);
    EXPECT_TRUE(a <is_not> b);
    EXPECT_TRUE(b <lt> a);
    EXPECT_TRUE(b <lt>= b <lt> a);
    EXPECT_TRUE(a <not_less> b);
    EXPECT_TRUE(a <is> b or a);
    EXPECT_TRUE(a <is> one_of(b, a));
    EXPECT_FALSE(a <near> b);
    EXPECT_TRUE(a <near(0.8)> b);
    EXPECT_TRUE(a <far(0.5)> b);
    EXPECT_TRUE(7 <in> a);
    EXPECT_TRUE(8 <not_in> a);
    EXPECT_EQ((match(a) |when| b |then| [] { return 1; } |when| a |then| [] { return 2; } |otherwise| [] { return 3; }),
              2);
}

TEST(OwnWords, WordWithoutFunction)
{
    big::number const a(6), b(5);
    EXPECT_EQ(a *big::dot* b, 30);
    EXPECT_EQ((a ^big::dot^ b), 3);
}

constexpr auto comes_after(int distance)
{
    return define_comparison<struct comes_after_name>([distance](int a, int b) { return a == b + distance; });
}

TEST(OwnWords, OwnComparisonWord)
{
    using namespace opword::words;
    constexpr auto divides = define_comparison<struct divides>([](int a, int b) { return b % a == 0; });
    static_assert(3 <divides> 9);
    static_assert(3 <divides> 9 <divides> 27 <!divides> 28);
    constexpr auto follows = comes_after(1);
    static_assert(3 <follows> 2 <follows> 1 and 1);
    EXPECT_FALSE(3 <divides> 10);
    EXPECT_TRUE(3 <!divides> 10);
    EXPECT_TRUE(3 <!!divides> 9);
    EXPECT_TRUE(3 <divides> 10 or 12);
    EXPECT_FALSE(3 <divides> 9 and 10);
    EXPECT_TRUE(3 <divides> all_of(9, 12));
    EXPECT_TRUE(0 <lt> 3 <divides> 9);
}

// Neither closure can be assigned in C++17, and one with captures never.
TEST(OwnWords, ResultsOfOwnComparisonWordsCanBeAssigned)
{
    using namespace opword::words;
    constexpr auto divides = define_comparison<struct divides>([](int a, int b) { return b % a == 0; });
    auto result = 3 <divides> 10;
    EXPECT_FALSE(result);
    result = 3 <divides> 9;
    EXPECT_TRUE(result);
    EXPECT_FALSE(result and 10);

    auto const leaves = [](std::string const& rest) {
        return define_comparison<struct leaves>([rest](int a, int b) { return std::to_string(b % a) == rest; });
    };
    auto const leaves_one = leaves("1");
    auto const leaves_two = leaves("2");
    auto other = 3 <leaves_one> 5;
    EXPECT_FALSE(other);
    other = 3 <leaves_two> 5;
    EXPECT_TRUE(other);
    EXPECT_TRUE(other and 8);  // the assigned result continues with its own word
    EXPECT_FALSE(other and 7);
    auto const& same = other;
    other = same;
    EXPECT_TRUE(other and 8);
}

TEST(OwnWords, AskingWhetherAnOperatorIsDefined)
{
    static_assert(is_defined_v<star, decltype(gcd), int, int>);
    static_assert(!is_defined_v<slash, decltype(gcd), int, int>);
    static_assert(is_defined_v<star, decltype(noted), int, std::string>);
    static_assert(!is_defined_v<star, decltype(noted), std::string, int>);
    static_assert(!is_defined_v<star, decltype(gcd(3)), int, int>);
    static_assert(is_defined_v<slash, decltype(opword::mod), int, unsigned>);
    static_assert(is_defined_v<slash, decltype(opword::mod), big::number const&, big::number>);
    static_assert(!is_defined_v<slash, decltype(opword::mod), std::string, int>);
    static_assert(is_defined_v<angle, decltype(opword::is), std::string, char const*>);
    static_assert(!is_defined_v<angle, decltype(opword::is), std::string, int>);
    static_assert(is_defined_v<angle_equal, decltype(opword::less), int, int>);
    static_assert(!is_defined_v<angle_equal, decltype(opword::is), int, int>);
    static_assert(!is_defined_v<star, decltype(opword::is), int, int>);
    static_assert(is_defined_v<angle, decltype(opword::in), int, std::string> == false);
    static_assert(is_defined_v<angle, decltype(opword::in), char, std::string>);
}

TEST(OwnWords, ExpressionsWithoutWordsAreUnchanged)
{
    int const a = 7;
    int const b = 2;
    EXPECT_EQ(a / b, 3);
    EXPECT_EQ(a % b, 1);
    EXPECT_EQ(a << b, 28);
    EXPECT_FALSE(a < b);
    static_assert(std::is_same_v<decltype(a < b), bool>);
    static_assert(std::is_same_v<decltype(a | b), int>);
}

}  // namespace
