// The header between macros of other people. Only compiled.
//
// FRAMEWORK 0 defines macros with many short names; 1 is GoogleTest, 2 Catch2, 3 doctest. HEADER_FIRST includes this
// library before them.
#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <exception>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#if HEADER_FIRST
#include <introspective.h>
#endif

#if FRAMEWORK == 0
#define A this_is_a_macro
#define B this_is_a_macro
#define C this_is_a_macro
#define D this_is_a_macro
#define E this_is_a_macro
#define F this_is_a_macro
#define I this_is_a_macro
#define N this_is_a_macro
#define T this_is_a_macro
#define X this_is_a_macro
#define Y this_is_a_macro
#define _ this_is_a_macro
#define CHECK(...) this is a macro
#define REQUIRE(...) this is a macro
#define IF(...) this is a macro
#define NOT(...) this is a macro
#define EMPTY this is a macro
#define FIRST(...) this is a macro
#define SECOND(...) this is a macro
#define EACH(...) this is a macro
#define FOR_EACH(...) this is a macro
#define EXPAND(...) this is a macro
#define CONCAT(...) this is a macro
#define STRINGIFY(...) this is a macro
#define COMMA this is a macro
#define Comma this is a macro
#define PUBLIC this is a macro
#define STATIC this is a macro
#define CONST this is a macro
#define VOID this is a macro
#define BOOL this is a macro
#define TRUE this is a macro
#define FALSE this is a macro
#define ERROR this is a macro
#define TEXT(...) this is a macro
#define NAME this is a macro
#define TYPE this is a macro
#define OUT this is a macro
#define IN this is a macro
#define DELETE this is a macro
#define PROPERTY this is a macro
#define ACCESS this is a macro
#define INTROSPECTION this is a macro
#define min(a, b) this is a macro
#define max(a, b) this is a macro
#define major this is a macro
#define minor this is a macro
#define unix this is a macro
#define linux this is a macro
#elif FRAMEWORK == 1
#include <gtest/gtest.h>
#elif FRAMEWORK == 2
#include <catch2/catch_test_macros.hpp>
#elif FRAMEWORK == 3
#include <doctest/doctest.h>
#endif

#include <introspective.h>

struct Base : introspective::Introspective<Base> {
    MemDeclReadonly(base, int) = 1;
};
struct Dog : introspective::Introspective<Dog, Base> {
    MemDeclReadwrite(name, std::string);
    MemDeclReadwrite(map, std::map<int, int>);
    MemDecl(static constexpr legs, int) = 4;
    FnDecl(bark, () const -> int) { return 1; }
    FnDecl(bark, (int times) const noexcept -> int) { return times; }
    FnDecl(convert, template(auto n, typename Type), requires(n > 0), (Type t) -> Type) { return n * t; }
    FnDeclGetter(age, () const -> int) { return 5; }
    FnDeclSetter(age, (int) -> void) {}
};
struct Point {
    int x, y;
};
INTROSPECT(Point, x, y);

using ScriptFn = int (*)(void*);
template <>
struct introspective::ArgsMarshalling<ScriptFn> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(void*) { return true; }
    template <bool isStatic, typename Arg>
    static auto FromEmbedded(void* object, std::size_t) -> std::remove_cvref_t<Arg>&
    {
        return *static_cast<std::remove_cvref_t<Arg>*>(object);
    }
    template <typename Type>
    static int ToEmbedded(void*, Type) { return 1; }
    static int ToEmbedded(void*) { return 0; }
    static int FailExtracted(void*) { return -1; }
};
static_assert(introspective::count<Dog> == 9 && introspective::count<Point> == 2);
static_assert(introspective::MarshalledFns<ScriptFn>(Dog::GetMembers()).size() == 9);
static_assert(introspective::DispatchedFns<ScriptFn>(Dog::GetMembers()).size() == 8);
static_assert(introspective::member_named<Dog, "convert">().Stencilled<3, int>() == &Dog::convert<3, int>);

#if FRAMEWORK == 0
// The macros are still there and unchanged.
#define TEXT_OF(...) TEXT_OF_(__VA_ARGS__)
#define TEXT_OF_(...) #__VA_ARGS__
static_assert(std::string_view(TEXT_OF(X)) == "this_is_a_macro" && std::string_view(TEXT_OF(A)) == "this_is_a_macro");
static_assert(std::string_view(TEXT_OF(CHECK(1))) == "this is a macro");
static_assert(std::string_view(TEXT_OF(IF(1))) == "this is a macro");
static_assert(std::string_view(TEXT_OF(EMPTY)) == "this is a macro");
static_assert(std::string_view(TEXT_OF(Comma)) == "this is a macro");
static_assert(std::string_view(TEXT_OF(NOT(1))) == "this is a macro");
static_assert(std::string_view(TEXT_OF(EACH(1))) == "this is a macro");
#elif FRAMEWORK == 1
TEST(Together, WithGoogleTest) { EXPECT_EQ(Dog().bark(), 1); }
#else
TEST_CASE("together") { CHECK(Dog().bark() == 1); }
#endif
