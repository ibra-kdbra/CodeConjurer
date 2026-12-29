// Classes that are described from outside with INTROSPECT.
#include <introspective.h>

#include <string>
#include <utility>

#include <gtest/gtest.h>

using introspective::count;
using introspective::member_at;
using introspective::member_named;
using introspective::MemberKind;

struct Point {
    double x, y;
    double length() const { return x * x + y * y; }
};
INTROSPECT(Point, x, y, length);
static_assert(introspective::count<Point> == 3);
static_assert(std::is_aggregate_v<Point>);
static_assert(member_at<Point, 0>().Name == "x" && member_at<Point, 2>().Name == "length");
static_assert(member_at<Point, 1>().Stencilled() == &Point::y && member_at<Point, 2>().Stencilled() == &Point::length);
static_assert(member_at<Point, 0>().IsReadable && member_at<Point, 0>().IsWritable);
static_assert(member_named<Point, "y">().get(Point{3, 4}) == 4);

namespace elsewhere {

struct Nothing {};
INTROSPECT(Nothing);
static_assert(count<Nothing> == 0);

struct Everything {
    int number = 1;
    int const fixed = 2;
    int list[2] = {3, 4};
    static inline int shared = 5;
    void set(int a) { number = a; }
    void set(double a, int b) { number = int(a) + b; }
    int set() const noexcept { return number; }
    static int set(char const*) { return 7; }
    int size() const { return 8; }
    void resize(int s) { number = s; }
    int variable(int a, ...) { return a; }
};
INTROSPECT(Everything, number, fixed, list, shared, (set, void(int)), (set, void(double, int)),
           (set, int() const noexcept), (set, int(char const*)), (size, introspective::Getter),
           (resize, void(int), introspective::Setter, introspective::As<"size">, introspective::Doc<"the size, in m">),
           (number, introspective::As<"readable">, introspective::Readonly), variable);
static_assert(count<Everything> == 12);
static_assert(!member_at<Everything, 1>().IsWritable && !member_at<Everything, 2>().IsWritable);
static_assert(member_at<Everything, 1>().IsConst && member_at<Everything, 3>().IsStatic);
static_assert(std::is_same_v<decltype(member_at<Everything, 4>())::Pointer, void (Everything::*)(int)>);
static_assert(std::is_same_v<decltype(member_at<Everything, 6>())::Pointer, int (Everything::*)() const noexcept>);
static_assert(std::is_same_v<decltype(member_at<Everything, 7>())::Pointer, int (*)(char const*)>);
static_assert(member_at<Everything, 8>().IsReadable && member_at<Everything, 8>().Kind == MemberKind::Function);
static_assert(member_at<Everything, 9>().IsWritable && member_at<Everything, 9>().Name == "resize");
static_assert(member_at<Everything, 9>().ScriptName == "size" && member_at<Everything, 9>().Help == "the size, in m");
static_assert(!member_at<Everything, 10>().IsWritable && member_at<Everything, 10>().ScriptName == "readable");
static_assert(member_at<Everything, 11>().IsVariadic);

// Base classes stand together with the class in parentheses.
struct Base {
    int b = 1;
    virtual int f() const { return 1; }
    virtual ~Base() = default;
};
struct Unknown {
    int u = 1;
};
struct Derived : Unknown, Base {
    int d = 2;
    int f() const override { return 2; }
};
INTROSPECT(Base, b, (f, introspective::Virtual));
INTROSPECT((Derived, Base, Unknown), d, f);
static_assert(count<Derived> == 4 && member_at<Derived, 2>().Name == "b");
static_assert(member_named<Base, "f">().IsVirtual && member_named<Derived, "f">().IsVirtual);

TEST(Description, BasesWorkWithObjectsOfTheDerivedClass)
{
    Derived object;
    EXPECT_EQ((member_named<Derived, "b">().get(object)), 1);
    EXPECT_EQ((member_at<Derived, 3>().call(object)), 2);  // Base::f, called virtually
}

// Names with commas.
INTROSPECT((std::pair<int, std::string>), first, second);
static_assert(count<std::pair<int, std::string>> == 2);

// A class with macros and a class with a description can be combined.
struct InClass : introspective::Introspective<InClass, Point> {
    MemDecl(name, int) = 0;
};
static_assert(count<InClass> == 4 && member_at<InClass, 1>().Name == "x");
struct FromInClass : InClass {
    int more = 0;
};
INTROSPECT((FromInClass, InClass), more);
static_assert(count<FromInClass> == 5 && member_at<FromInClass, 1>().Name == "name");

TEST(Description, ClassesInFunctions)
{
    struct Local {
        int a;
        double b;
        int f() const { return a; }
    };
    INTROSPECT(Local, a, b, f);
    static_assert(count<Local> == 3);
    Local object{1, 2.5};
    EXPECT_EQ((member_named<Local, "b">().get(object)), 2.5);
    EXPECT_EQ((member_named<Local, "f">().call(object)), 1);
}

class HasNested {
public:
    struct Nested {
        int n;
    };
    INTROSPECT(Nested, n);
};
static_assert(count<HasNested::Nested> == 1);

}  // namespace elsewhere
