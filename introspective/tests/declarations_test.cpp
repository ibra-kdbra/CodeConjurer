// Every form of declaring a member. Almost everything is checked while compiling.
#include <introspective.h>

#include <array>
#include <compare>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <gtest/gtest.h>

using introspective::All;
using introspective::count;
using introspective::has_member;
using introspective::member_at;
using introspective::member_named;
using introspective::MemberAccess;
using introspective::MemberKind;
using introspective::TypeList;

namespace {

// ----- functions

struct Functions : introspective::Introspective<Functions> {
    static constexpr int default_value = 4;
    int value = 1;

    FnDecl(plain, (int a) -> int) { return a + value; }
    FnDecl(constant, () const -> int) { return value; }
    FnDecl(changeable, () volatile -> int) { return value; }
    FnDecl(both, () const volatile -> int) { return value; }
    FnDecl(on_lvalue, () & -> int) { return value; }
    FnDecl(on_constant_lvalue, () const& -> int) { return value; }
    FnDecl(on_rvalue, () && -> int) { return value; }
    FnDecl(never_throws, (double a) noexcept -> double) { return a; }
    FnDecl(everything, (char a, long b) const volatile& noexcept -> long) { return a + b; }
    FnDecl(with_defaults, (int a = default_value, std::string b = "a, b") -> int) { return a + int(b.size()); }
    FnDecl(variable_arguments, (int a, ...) -> int) { return a; }
    FnDecl(static fixed, (int a) -> int) { return a * 2; }
    FnDecl(static constexpr inline many_words, (int a) noexcept -> int) { return a * 3; }
    FnDecl(constexpr computed, (int a) const -> int) { return a * 4; }
    FnDecl(inline defined_later, (int a) -> std::map<int, int>);
    FnDecl(deduced, (int a)) { return a * 0.5; }
    FnDecl(operator+, (int a) const -> int) { return a + value; }
    FnDecl(operator(), (int a, int b) const -> int) { return a * b; }
    FnDecl(operator==, (Functions const& other) const -> bool) { return value == other.value; }
    FnDecl(returns_reference, () -> int&) { return value; }
    FnDecl(returns_pointer, () -> int (*)(int)) { return &fixed; }
    FnDecl(takes_types_with_commas, (std::map<int, int> const& a, std::function<int(int, int)> b) -> int)
    {
        return int(a.size()) + b(1, 2);
    }
};
std::map<int, int> Functions::defined_later(int a) { return {{a, a}}; }

template <introspective::Literal Name>
using type_in_functions = typename decltype(member_named<Functions, Name>())::Type;

static_assert(count<Functions> == 22);
static_assert(std::is_same_v<type_in_functions<"plain">, int(int)>);
static_assert(std::is_same_v<type_in_functions<"constant">, int() const>);
static_assert(std::is_same_v<type_in_functions<"changeable">, int() volatile>);
static_assert(std::is_same_v<type_in_functions<"both">, int() const volatile>);
static_assert(std::is_same_v<type_in_functions<"on_lvalue">, int()&>);
static_assert(std::is_same_v<type_in_functions<"on_constant_lvalue">, int() const&>);
static_assert(std::is_same_v<type_in_functions<"on_rvalue">, int() &&>);
static_assert(std::is_same_v<type_in_functions<"never_throws">, double(double) noexcept>);
static_assert(std::is_same_v<type_in_functions<"everything">, long(char, long) const volatile& noexcept>);
static_assert(std::is_same_v<type_in_functions<"with_defaults">, int(int, std::string)>);
static_assert(std::is_same_v<type_in_functions<"variable_arguments">, int(int, ...)>);
static_assert(std::is_same_v<type_in_functions<"fixed">, int(int)>);
static_assert(std::is_same_v<type_in_functions<"many_words">, int(int) noexcept>);
static_assert(std::is_same_v<type_in_functions<"computed">, int(int) const>);
static_assert(std::is_same_v<type_in_functions<"defined_later">, std::map<int, int>(int)>);
static_assert(std::is_same_v<type_in_functions<"deduced">, double(int)>);
static_assert(std::is_same_v<type_in_functions<"operator+">, int(int) const>);
static_assert(std::is_same_v<type_in_functions<"operator()">, int(int, int) const>);
static_assert(std::is_same_v<type_in_functions<"operator==">, bool(Functions const&) const>);
static_assert(std::is_same_v<type_in_functions<"returns_reference">, int&()>);
static_assert(std::is_same_v<type_in_functions<"returns_pointer">, int (*())(int)>);
static_assert(std::is_same_v<type_in_functions<"takes_types_with_commas">,
                             int(std::map<int, int> const&, std::function<int(int, int)>)>);

static_assert(member_named<Functions, "fixed">().IsStatic && !member_named<Functions, "plain">().IsStatic);
static_assert(member_named<Functions, "many_words">().IsStatic && member_named<Functions, "many_words">().IsNoexcept);
static_assert(member_named<Functions, "constant">().IsConst && !member_named<Functions, "plain">().IsConst);
static_assert(member_named<Functions, "never_throws">().IsNoexcept && member_named<Functions, "never_throws">().Arity == 1);
static_assert(member_named<Functions, "variable_arguments">().IsVariadic);
static_assert(member_named<Functions, "plain">().Stencilled() == &Functions::plain);
static_assert(member_named<Functions, "fixed">().Stencilled() == &Functions::fixed);
static_assert(member_named<Functions, "many_words">().Stencilled()(2) == 6);
static_assert(std::is_same_v<decltype(member_named<Functions, "everything">())::Parameters, TypeList<char, long>>);
static_assert(std::is_same_v<decltype(member_named<Functions, "everything">())::Result, long>);
static_assert(std::is_same_v<decltype(member_named<Functions, "everything">())::Pointer,
                             long (Functions::*)(char, long) const volatile& noexcept>);
static_assert(member_named<Functions, "plain">().Kind == MemberKind::Function);
static_assert(!member_named<Functions, "plain">().IsReadable && !member_named<Functions, "plain">().IsWritable);

TEST(Declarations, FunctionsCanBeCalledThroughTheirDescription)
{
    Functions object;
    EXPECT_EQ((member_named<Functions, "plain">().call(object, 5)), 6);
    EXPECT_EQ((member_named<Functions, "on_rvalue">().call(object)), 1);
    EXPECT_EQ((member_named<Functions, "fixed">().call(5)), 10);
    EXPECT_EQ((object.*member_named<Functions, "deduced">().Stencilled())(5), 2.5);
    member_named<Functions, "returns_reference">().call(object) = 7;
    EXPECT_EQ(object.value, 7);
    EXPECT_EQ(object.with_defaults(), 8);
}

// ----- overloaded functions

struct Overloaded : introspective::Introspective<Overloaded> {
    FnDecl(f, (int) -> int) { return 1; }
    FnDecl(f, (double, double b = 1.5) const noexcept -> int) { return 2 + int(b); }
    FnDecl(f, () -> std::string) { return "f"; }
    FnDecl(static f, (char const*) -> int) { return 4; }
    FnDecl(static f, (Overloaded) noexcept -> int) { return 5; }
    int f(long) { return 6; }  // not recorded
};
static_assert(count<Overloaded> == 5);
static_assert(std::is_same_v<decltype(member_at<Overloaded, 0>())::Pointer, int (Overloaded::*)(int)>);
static_assert(
    std::is_same_v<decltype(member_at<Overloaded, 1>())::Pointer, int (Overloaded::*)(double, double) const noexcept>);
static_assert(std::is_same_v<decltype(member_at<Overloaded, 2>())::Pointer, std::string (Overloaded::*)()>);
static_assert(std::is_same_v<decltype(member_at<Overloaded, 3>())::Pointer, int (*)(char const*)>);
static_assert(std::is_same_v<decltype(member_at<Overloaded, 4>())::Pointer, int (*)(Overloaded) noexcept>);

TEST(Declarations, OverloadedFunctionsKeepTheirPointers)
{
    Overloaded object;
    EXPECT_EQ((member_at<Overloaded, 0>().call(object, 1)), 1);
    EXPECT_EQ((member_at<Overloaded, 1>().call(object, 1, 1)), 3);
    EXPECT_EQ((member_at<Overloaded, 3>().call("")), 4);
    EXPECT_EQ((member_at<Overloaded, 4>().call(object)), 5);
}

// ----- virtual functions

struct Shape : introspective::Introspective<Shape> {
    FnDecl(virtual area, () const -> double) = 0;
    FnDecl(virtual name, () const -> std::string) { return "shape"; }
    FnDecl(corners, () const -> int) { return 0; }
    FnDecl(virtual clone, () const -> Shape*) { return nullptr; }
    virtual ~Shape() = default;
};
struct Square final : introspective::Introspective<Square, Shape> {
    FnDecl(area, () const noexcept -> double) override { return 4; }
    FnDecl(name, () const -> std::string) final { return "square"; }
    FnDecl(corners, () const -> int) { return 4; }  // hides the function of the base class
    FnDecl(clone, () const -> Square*) override { return new Square(); }
    FnDecl(size, () const -> int) { return 1; }
};
struct Comparable : introspective::Introspective<Comparable> {
    MemDecl(value, int) = 0;
    FnDecl(operator<=>, (Comparable const&) const -> std::strong_ordering) = default;
    FnDecl(operator==, (Comparable const&) const -> bool) = default;
};
static_assert(count<Comparable> == 3 && Comparable() == Comparable());
static_assert(member_named<Comparable, "operator==">().call(Comparable(), Comparable()));
struct Ordered : introspective::Introspective<Ordered, Comparable> {
    MemDecl(more, double) = 0;
    FnDecl(operator<=>, (Ordered const&) const -> std::partial_ordering) = default;
    FnDecl(operator==, (Ordered const&) const -> bool) = default;
};
constexpr Ordered ordered(int value, double more)
{
    Ordered result;
    result.value = value;
    result.more = more;
    return result;
}
static_assert(ordered(1, 2) == ordered(1, 2) && ordered(1, 2) != ordered(2, 2) && ordered(1, 2) != ordered(1, 3));
static_assert(ordered(1, 2) < ordered(1, 3));
template <class T>
concept HasEquality = requires(T a, T b) { a == b; };
static_assert(HasEquality<Comparable> && !HasEquality<Square>);
static_assert(std::is_abstract_v<Shape> && !std::is_abstract_v<Square>);
static_assert(count<Shape> == 4 && count<Square> == 9);
static_assert(member_at<Shape, 0>().IsVirtual && member_at<Shape, 1>().IsVirtual && !member_at<Shape, 2>().IsVirtual);
static_assert(member_at<Square, 0>().IsVirtual && member_at<Square, 1>().IsVirtual && !member_at<Square, 2>().IsVirtual);
static_assert(member_at<Square, 3>().IsVirtual && !member_at<Square, 4>().IsVirtual);

struct Unlisted {
    virtual int listed_base_is_not_reflective() const { return 1; }
    virtual ~Unlisted() = default;
};
struct OverridesUnlisted : introspective::Introspective<OverridesUnlisted, Unlisted> {
    FnDecl(listed_base_is_not_reflective, () const noexcept -> int) override { return 2; }
    FnDecl(another, () const -> int) { return 2; }
};
static_assert(member_at<OverridesUnlisted, 0>().IsVirtual && !member_at<OverridesUnlisted, 1>().IsVirtual);

TEST(Declarations, VirtualFunctionsAreCalledVirtually)
{
    Square square;
    Shape& shape = square;
    EXPECT_EQ((member_at<Shape, 0>().call(shape)), 4);
    EXPECT_EQ((member_at<Shape, 2>().call(shape)), 0);
    EXPECT_EQ((member_named<Square, "corners">().call(square)), 4);
}

// ----- templates

struct Templates : introspective::Introspective<Templates> {
    FnDecl(repeat, template(auto n, typename T), requires(n > 0 && sizeof(T) > 0), (T t) -> T) { return T(n * t); }
    FnDecl(static types_first, template(typename T, auto n), (T t) -> T) { return T(t + n); }
    FnDecl(static pack_of_types, template(typenames Ts), (Ts... ts) -> int) { return int(sizeof...(Ts)) + (0 + ... + int(ts)); }
    FnDecl(static pack_of_values, template(autos ns), () -> int) { return (0 + ... + int(ns)); }
    FnDecl(static mixed, template(typename First, auto n, typenames Ts), (First) -> int) { return int(n + sizeof...(Ts)); }
    FnDecl(static alternating, template(auto a, typename T, auto b, autos more), () -> int)
    {
        return int(a + sizeof(T) + b + sizeof...(more));
    }
    FnDecl(static with_defaults, template(typename T = short, int n = 3), () -> int) { return int(sizeof(T)) + n; }
    FnDecl(static with_condition_and_commas, template(class A, class B), requires(std::is_same_v<A, B>),
           (std::map<A, B>) -> std::map<A, B>)
    {
        return {};
    }
    FnDecl(static template_of_template, template(template <class, class> class Pair), () -> int) { return 1; }
};
static_assert(count<Templates> == 9);
static_assert(member_at<Templates, 0>().Kind == MemberKind::Template);
static_assert(member_at<Templates, 0>().Name == "repeat");
static_assert(std::is_same_v<decltype(member_at<Templates, 0>().Stencilled<3, int>()), int (Templates::*)(int)>);
static_assert(member_at<Templates, 0>().Stencilled<3, int>() == &Templates::repeat<3, int>);
static_assert(member_at<Templates, 1>().Stencilled<int, 3>() == &Templates::types_first<int, 3>);
static_assert(member_at<Templates, 2>().Stencilled<int, char, long, int, int>() ==
              &Templates::pack_of_types<int, char, long, int, int>);
static_assert(member_at<Templates, 3>().Stencilled<1, 2, 3, 4, 5>() == &Templates::pack_of_values<1, 2, 3, 4, 5>);
static_assert(member_at<Templates, 4>().Stencilled<int, 3, char, char>() == &Templates::mixed<int, 3, char, char>);
static_assert(member_at<Templates, 5>().Stencilled<1, char, 'a', 3u, 4>() == &Templates::alternating<1, char, 'a', 3u, 4>);
static_assert(member_at<Templates, 6>().Stencilled<>() == &Templates::with_defaults<>);
static_assert(member_at<Templates, 6>().Stencilled<int>() == &Templates::with_defaults<int>);
static_assert(member_at<Templates, 7>().Stencilled<int, int>() == &Templates::with_condition_and_commas<int, int>);

TEST(Declarations, TemplatesAreGivenTheirArguments)
{
    Templates object;
    EXPECT_EQ((object.*member_at<Templates, 0>().Stencilled<3, double>())(1.5), 4.5);
    EXPECT_EQ((member_at<Templates, 4>().Stencilled<int, 3, char, char>()(1)), 5);
}

// ----- variables

struct Move {
    Move() = default;
    Move(Move&&) = default;
    Move& operator=(Move&&) = default;
};

int referenced = 5;

struct Variables : introspective::Introspective<Variables> {
    MemDecl(number, int) = 1;
    MemDeclReadonly(readable, double) = 2.5;
    MemDeclWriteonly(writable, int){3};
    MemDeclReadwrite(text, ::std::string) = "text";
    MemDecl(map, std::map<int, int>) = {{1, 2}, {3, 4}};
    MemDecl(array, int[3]) = {1, 2, 3};
    MemDecl(function, int (*)(int, int)) = nullptr;
    MemDecl(member_pointer, int Move::*) = nullptr;
    MemDecl(reference, int&) = referenced;
    MemDecl(bits, unsigned) : 3 = 5;
    MemDecl(static constexpr limit, int) = 10;
    MemDecl(static inline shared, std::string) = "shared";
    MemDecl(static declared_only, int);
    MemDecl(const fixed, int) = 7;
    MemDecl(constant, int const) = 8;
    MemDecl(mutable cache, int) = 9;
    MemDecl(movable, Move);
    MemDecl(pointer, std::unique_ptr<int>);
    MemDeclReadwrite(writable_reference, int&) = referenced;
};
int Variables::declared_only = 11;

template <introspective::Literal Name>
using type_in_variables = typename decltype(member_named<Variables, Name>())::Type;

static_assert(count<Variables> == 19);
static_assert(std::is_same_v<type_in_variables<"number">, int>);
static_assert(std::is_same_v<type_in_variables<"text">, std::string>);
static_assert(std::is_same_v<type_in_variables<"map">, std::map<int, int>>);
static_assert(std::is_same_v<type_in_variables<"array">, int[3]>);
static_assert(std::is_same_v<type_in_variables<"function">, int (*)(int, int)>);
static_assert(std::is_same_v<type_in_variables<"reference">, int&>);
static_assert(std::is_same_v<type_in_variables<"bits">, unsigned>);
static_assert(std::is_same_v<type_in_variables<"limit">, int const>);
static_assert(std::is_same_v<type_in_variables<"fixed">, int const>);
static_assert(std::is_same_v<type_in_variables<"constant">, int const>);
static_assert(member_named<Variables, "number">().Stencilled() == &Variables::number);
static_assert(member_named<Variables, "limit">().Stencilled() == &Variables::limit);
static_assert(*member_named<Variables, "limit">().Stencilled() == 10);
static_assert(member_named<Variables, "declared_only">().Stencilled() == &Variables::declared_only);
static_assert(member_named<Variables, "limit">().IsStatic && member_named<Variables, "limit">().IsConst);
static_assert(!member_named<Variables, "number">().IsStatic && !member_named<Variables, "number">().IsConst);
static_assert(member_named<Variables, "number">().Kind == MemberKind::Data);
static_assert(!member_named<Variables, "number">().IsReadable && !member_named<Variables, "number">().IsWritable);
static_assert(member_named<Variables, "readable">().IsReadable && !member_named<Variables, "readable">().IsWritable);
static_assert(!member_named<Variables, "writable">().IsReadable && member_named<Variables, "writable">().IsWritable);
static_assert(member_named<Variables, "text">().IsReadable && member_named<Variables, "text">().IsWritable);

TEST(Declarations, VariablesCanBeReadAndWritten)
{
    Variables object;
    Variables const& constant = object;
    EXPECT_EQ((member_named<Variables, "number">().get(object)), 1);
    member_named<Variables, "number">().set(object, 5);
    EXPECT_EQ(object.number, 5);
    member_named<Variables, "number">().get(object) = 6;
    EXPECT_EQ(object.number, 6);
    static_assert(std::is_same_v<decltype(member_named<Variables, "number">().get(constant)), int const&>);
    static_assert(std::is_same_v<decltype(member_named<Variables, "number">().get(Variables())), int&&>);
    EXPECT_EQ((member_named<Variables, "array">().get(constant)[2]), 3);
    EXPECT_EQ((member_named<Variables, "map">().get(constant).at(3)), 4);

    EXPECT_EQ(&(member_named<Variables, "reference">().get(object)), &referenced);
    member_named<Variables, "reference">().set(object, 6);
    EXPECT_EQ(referenced, 6);
    EXPECT_EQ((member_named<Variables, "bits">().get(constant)), 5U);
    member_named<Variables, "bits">().set(object, 2);
    EXPECT_EQ(object.bits, 2U);

    EXPECT_EQ((member_named<Variables, "shared">().get()), "shared");
    EXPECT_EQ((member_named<Variables, "shared">().get(object)), "shared");
    member_named<Variables, "shared">().set("changed");
    EXPECT_EQ(Variables::shared, "changed");
    member_named<Variables, "pointer">().set(object, std::make_unique<int>(3));
    EXPECT_EQ(*object.pointer, 3);
}

// ----- properties made of functions

struct Lamp : introspective::Introspective<Lamp> {
    double power = 5;
    FnDeclGetter(watts, () const -> double) { return power; }
    FnDeclSetter(watts, (double w) -> void) { power = w; }
    FnDeclGetter(static count, () -> int) { return 1; }
};
static_assert(count<Lamp> == 3);
static_assert(member_at<Lamp, 0>().IsReadable && !member_at<Lamp, 0>().IsWritable);
static_assert(!member_at<Lamp, 1>().IsReadable && member_at<Lamp, 1>().IsWritable);
static_assert(member_at<Lamp, 0>().Kind == MemberKind::Function);
static_assert(std::is_same_v<decltype(member_at<Lamp, 1>())::Type, void(double)>);

// ----- private sections

class Safe : public introspective::Introspective<Safe> {
    MemDeclReadwrite(code, int) = 1234;
    FnDecl(open, (int c) -> bool) { return c == code; }
    FnDecl(open, () -> bool) { return false; }

public:
    FnDecl(knock, () const -> int) { return 3; }

protected:
    FnDecl(repair, () -> void) {}
    MemDecl(static inline repairs, int) = 0;

private:
    INTROSPECTIVE_NOTE(introspective::Offered);
    MemDeclReadonly(owner, std::string) = "Ada";
};
static_assert(count<Safe> == 1 && Safe::GetReflectiveMemberCount() == 1);
static_assert(count<Safe, All> == 7 && Safe::GetReflectiveMemberCount<All>() == 7);
static_assert(decltype(Safe::GetMembers())::Len == 1 && decltype(Safe::GetMembers<All>())::Len == 7);
static_assert(member_at<Safe, 0>().Name == "knock");
static_assert(member_at<Safe, 0, All>().Access == MemberAccess::Private);
static_assert(member_at<Safe, 2, All>().Access == MemberAccess::Private);
static_assert(member_at<Safe, 3, All>().Access == MemberAccess::Public);
static_assert(member_at<Safe, 4, All>().Access == MemberAccess::Protected);
static_assert(member_at<Safe, 5, All>().Access == MemberAccess::Protected);
static_assert(!member_at<Safe, 0, All>().IsOffered && member_at<Safe, 3, All>().IsOffered);
static_assert(member_at<Safe, 6, All>().IsOffered && member_at<Safe, 6, All>().Access == MemberAccess::Private);
static_assert(!has_member<Safe, "code"> && has_member<Safe, "code", All>);

union Bits {
    INTROSPECTIVE_CLASS(Bits);
    MemDecl(number, unsigned) = 0;
    MemDecl(real, float);

private:
    MemDecl(byte, char);
};
static_assert(count<Bits> == 2 && count<Bits, All> == 3 && member_at<Bits, 2, All>().Access == MemberAccess::Private);

TEST(Declarations, PrivateMembersCanBeUsedThroughTheirDescription)
{
    Safe safe;
    EXPECT_EQ((member_named<Safe, "code", All>().get(safe)), 1234);
    EXPECT_TRUE((member_at<Safe, 1, All>().call(safe, 1234)));
    EXPECT_FALSE((member_at<Safe, 2, All>().call(safe)));
}

// ----- notes

struct Noted : introspective::Introspective<Noted> {
    MemDecl(before, int) = 0;
    INTROSPECTIVE_NOTE(introspective::Doc<"the wanted temperature, in degrees">, introspective::As<"goal">);
    MemDeclReadwrite(target, double) = 0;
    INTROSPECTIVE_NOTE(introspective::Doc<"goes one step">);
    FnDecl(step, () -> void) {}
    MemDecl(after, int) = 0;
};
static_assert(member_at<Noted, 1>().Name == "target" && member_at<Noted, 1>().ScriptName == "goal");
static_assert(member_at<Noted, 1>().Help == "the wanted temperature, in degrees");
static_assert(member_at<Noted, 2>().Name == "step" && member_at<Noted, 2>().ScriptName == "step");
static_assert(member_at<Noted, 2>().Help == "goes one step");
static_assert(member_at<Noted, 0>().Help.empty() && member_at<Noted, 3>().Help.empty());

struct DerivedFromNoted : introspective::Introspective<DerivedFromNoted, Noted> {
    MemDecl(first, int) = 0;
    MemDecl(second, int) = 0;  // has the number of the member of Noted that has a note
};
static_assert(member_at<DerivedFromNoted, 1>().Name == "second" && member_at<DerivedFromNoted, 1>().Help.empty());
static_assert(member_at<DerivedFromNoted, 3>().ScriptName == "goal");

// ----- positions in the text

struct OneLine : introspective::Introspective<OneLine> { MemDecl(a, int); MemDecl(b, int); FnDecl(c, () -> int) { return 1; } FnDecl(c, (int) -> int) { return 2; } };
static_assert(count<OneLine> == 4 && member_at<OneLine, 1>().Name == "b" && member_at<OneLine, 3>().Arity == 1);

#define PROPERTY(name, type)                                                                                           \
    MemDecl(name##_, type){};                                                                                          \
    FnDeclGetter(name, () const -> type) { return name##_; }                                                           \
    FnDeclSetter(name, (type value) -> void) { name##_ = value; }

struct FromMacros : introspective::Introspective<FromMacros> {
    PROPERTY(width, int)  // three members in one line
#if 0
    MemDecl(switched_off, int);
#endif
    /* MemDecl(in_a_comment, int); */
    PROPERTY(height, double)
#if 1
    MemDecl(switched_on, int);
#endif
};
static_assert(count<FromMacros> == 7);
static_assert(member_at<FromMacros, 3>().Name == "height_" && member_at<FromMacros, 6>().Name == "switched_on");

// ----- where classes can stand

struct Empty : introspective::Introspective<Empty> {};
static_assert(count<Empty> == 0 && count<Empty, All> == 0 && std::is_empty_v<Empty>);

struct Outer : introspective::Introspective<Outer> {
    MemDecl(before, int) = 1;
    struct Inner : introspective::Introspective<Inner> {
        MemDecl(inside, char) = 'i';
        MemDecl(inside2, char) = 'j';
    };
    struct Quiet : introspective::Introspective<Quiet> {};
    template <class T>
    struct Box : introspective::Introspective<Box<T>> {
        MemDecl(boxed, T) = {};
        MemDecl(boxed2, T) = {};
    };
    template <class T>
    struct EmptyBox : introspective::Introspective<EmptyBox<T>> {};
    MemDecl(after, Inner) = {};
};
static_assert(count<Outer> == 2 && count<Outer::Inner> == 2 && count<Outer::Quiet> == 0);
static_assert(count<Outer::Box<int>> == 2 && member_at<Outer::Box<int>, 0>().Name == "boxed");
static_assert(member_at<Outer::Box<int>, 1>().Name == "boxed2" && count<Outer::EmptyBox<int>> == 0);
static_assert(member_at<Outer::Inner, 0>().Name == "inside" && member_at<Outer, 1>().Name == "after");

template <class T, int Size>
struct Table : introspective::Introspective<Table<T, Size>> {
    MemDeclReadwrite(first, T) = {};
    MemDecl(all, std::array<T, Size>) = {};
    FnDecl(get, (int i) const -> T const&) { return all[i]; }
    FnDecl(get, (int i) -> T&) { return all[i]; }
    FnDecl(convert, template(typename U), (U u) -> T) { return T(u); }
    FnDecl(static size, () -> int) { return Size; }
    INTROSPECTIVE_NOTE(introspective::Doc<"last">);
    MemDecl(last, T*) = nullptr;
};
static_assert(count<Table<int, 3>> == 7 && count<Table<std::string, 2>> == 7);
static_assert(std::is_same_v<decltype(member_at<Table<char, 3>, 2>())::Type, char const&(int) const>);
static_assert(std::is_same_v<decltype(member_at<Table<char, 3>, 3>())::Type, char&(int)>);
static_assert(member_at<Table<char, 3>, 4>().Stencilled<long>() == &Table<char, 3>::convert<long>);
static_assert(member_at<Table<char, 3>, 6>().Help == "last" && member_at<Table<char, 3>, 5>().Help.empty());

template <class T>
struct Table<T, 0> : introspective::Introspective<Table<T, 0>> {
    MemDecl(nothing, T) = {};
};
template <>
struct Table<void, 0> : introspective::Introspective<Table<void, 0>> {
    MemDecl(a, int) = 0;
    MemDecl(b, int) = 0;
    MemDecl(c, int) = 0;
};
static_assert(count<Table<int, 0>> == 1 && count<Table<void, 0>> == 3);

}  // namespace

namespace company {
namespace introspective {  // has the name of the library
struct NotTheLibrary {};
}  // namespace introspective
struct Record : ::introspective::Introspective<Record> {
    MemDeclReadwrite(id, int) = 0;
    FnDecl(static twice, (int a) -> int) { return 2 * a; }
    FnDecl(twice, (int a, int b) -> int) { return 2 * a * b; }
    FnDecl(convert, template(typename T), (T t) -> T) { return t; }
};
static_assert(::introspective::count<Record> == 4);
static_assert(::introspective::member_at<Record, 3>().Stencilled<int>() == &Record::convert<int>);
}  // namespace company

namespace {

// Members with names that the library and its description use themselves.
struct Names : introspective::Introspective<Names> {
    MemDeclReadwrite(introspective, int) = 1;
    MemDecl(Introspective, int) = 2;
    MemDecl(GetMembers, int) = 3;
    MemDecl(GetReflectiveMemberCount, int) = 4;
    MemDecl(Name, int) = 5;
    MemDecl(Fn, int) = 6;
    MemDecl(Len, int) = 7;
    MemDecl(get, int) = 8;
    MemDecl(set, int) = 9;
    MemDecl(count, int) = 10;
    MemDecl(detail, int) = 11;
    MemDecl(Stencilled, int) = 12;
    MemDecl(form, int) = 13;
    MemDecl(name, int) = 14;
    MemDecl(finder, int) = 15;
    MemDecl(value, int) = 16;
    MemDecl(type, int) = 17;
    MemDecl(self, int) = 18;
    FnDecl(call, () -> int) { return 19; }
    FnDecl(call, (int a) -> int) { return a; }
    FnDecl(templates, template(typename get, auto set), () -> int) { return int(set); }
    MemDecl(requires_, int) = 20;
    MemDecl(template_, int) = 21;
};
static_assert(count<Names> == 23);

TEST(Declarations, NamesOfTheLibraryAreFreeForMembers)
{
    Names object;
    int expected = 1;
    introspective::for_each<Names>([&](auto member) {
        if constexpr (member.Kind == MemberKind::Data) {
            if (expected <= 18) {
                EXPECT_EQ(member.get(object), expected) << member.Name;
                ++expected;
            }
        }
    });
    EXPECT_EQ(expected, 19);
}

// A class without the base class: it stays an aggregate.
struct Plain {
    INTROSPECTIVE_CLASS(Plain);
    MemDeclReadwrite(x, int) = 0;
    MemDeclReadwrite(y, int) = 0;
    FnDecl(constexpr sum, () const -> int) { return x + y; }
};
static_assert(count<Plain> == 3 && std::is_aggregate_v<Plain> && sizeof(Plain) == 2 * sizeof(int));
static_assert(Plain{3, 4}.sum() == 7);
static_assert(member_named<Plain, "y">().get(Plain{3, 4}) == 4);

struct Same {
    double target, current;
    int serial;
};
struct Reflecting : introspective::Introspective<Reflecting> {
    MemDecl(target, double);
    MemDecl(current, double);
    MemDecl(serial, int);
};
static_assert(sizeof(Same) == sizeof(Reflecting) && std::is_trivially_copyable_v<Reflecting> &&
              std::is_trivially_default_constructible_v<Reflecting>);

TEST(Declarations, ClassesInFunctions)
{
    struct Local : introspective::Introspective<Local> {
        MemDeclReadwrite(a, int) = 1;
        FnDecl(f, (int b) const -> int) { return a + b; }
        FnDecl(f, () const -> int) { return a; }
    };
    static_assert(count<Local> == 3);
    Local object;
    EXPECT_EQ((member_at<Local, 1>().call(object, 2)), 3);
}

}  // namespace
