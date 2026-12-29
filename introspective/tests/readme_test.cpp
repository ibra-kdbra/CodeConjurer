// The parts of the README that do not come from one of the examples.
#include <introspective.h>

#include <cstdarg>
#include <cstdio>
#include <exception>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

namespace {

// ----- the forms of a declaration

class Box : public introspective::Introspective<Box> {
public:
    MemDecl(content, int) = 5;
    MemDecl(table, std::map<int, int>);
    MemDecl(static constexpr limit, int) = 100;
    MemDecl(sides, double[3]) = {1, 2, 3};
    MemDeclReadonly(serial, long) = 7;
    MemDeclWriteonly(password, std::string);
    MemDeclReadwrite(name, std::string) = "box";

    FnDecl(add, (int a, int b = 1) -> int) { return a + b; }
    FnDecl(area, () const noexcept -> double);
    FnDecl(static twice, (int n) -> int) { return 2 * n; }
    FnDecl(virtual open, () -> bool) { return true; }
    FnDecl(take_name, () && -> std::string) { return std::move(name); }
    FnDecl(print, (char const* format, ...) const -> void);
    FnDecl(largest, template(typename T), (T a, T b) const -> T) { return a < b ? b : a; }
    FnDecl(filled, template(typename T, auto n), requires(n > 0), (T t) const -> std::vector<T>)
    {
        return std::vector<T>(n, t);
    }
    FnDeclGetter(is_empty, () const -> bool) { return content == 0; }
    FnDeclSetter(volume, (double v) -> void) { sides[0] = v / sides[1] / sides[2]; }
    virtual ~Box() = default;
};

double Box::area() const noexcept
{
    return 2 * (sides[0] * sides[1] + sides[1] * sides[2] + sides[2] * sides[0]);
}

void Box::print(char const* format, ...) const
{
    std::va_list arguments;
    va_start(arguments, format);
    std::vprintf(format, arguments);
    va_end(arguments);
}

static_assert(introspective::count<Box> == 17);
static_assert(introspective::UncallableNames(Box::GetMembers()) ==
              std::array<introspective::Text, 4>{"take_name", "print", "largest", "filled"});

TEST(Readme, FormsOfDeclarations)
{
    Box box;
    EXPECT_EQ(box.area(), 22);
    EXPECT_EQ((box.filled<int, 3>(4)), (std::vector{4, 4, 4}));
    EXPECT_EQ(box.largest(2, 3), 3);
    introspective::member_named<Box, "volume">().call(box, 12);
    EXPECT_EQ(box.sides[0], 2);
    EXPECT_TRUE(box.open());
    EXPECT_FALSE(box.is_empty());
    EXPECT_EQ(box.add(1) + Box::twice(2), 6);
    EXPECT_EQ(std::move(box).take_name(), "box");
}

// ----- questions

struct Point : introspective::Introspective<Point> {
    MemDecl(x, int) = 1;
    MemDecl(y, int) = 2;
    FnDecl(move, (int by) -> void) { x += by, y += by; }
    FnDecl(move, (int by_x, int by_y) -> void) { x += by_x, y += by_y; }
};
struct Named : introspective::Introspective<Named, Point> {
    MemDecl(name, std::string) = "origin";
};

constexpr auto x = introspective::member_named<Point, "x">();
static_assert(x.Name == "x" && x.Kind == introspective::MemberKind::Data && !x.IsStatic);
static_assert(std::is_same_v<decltype(x)::Type, int>);
static_assert(x.Stencilled() == &Point::x);

static_assert(introspective::has_member<Point, "move", void(int)>);
static_assert(!introspective::has_member<Point, "rotate">);
static_assert(introspective::members_named<Point, "move">().Len == 2);
static_assert(introspective::member_named<Point, "move">().Arity == 1);  // the first one
static_assert(introspective::member_at<Named, 1>().Name == "x");  // members of the base classes stand behind the own ones
static_assert(introspective::ShortTypeName<Point>() == "Point");

template <introspective::Introspected Class>
std::string to_text(Class const& object)
{
    std::ostringstream text;
    introspective::for_each<Class>([&](auto member) {
        if constexpr (member.Kind == introspective::MemberKind::Data)
            text << member.Name << '=' << member.get(object) << ' ';
    });
    return text.str();
}

TEST(Readme, Questions)
{
    Named object;
    x.set(object, 5);
    introspective::member_named<Point, "move", void(int, int)>().call(object, 1, 10);
    EXPECT_EQ(to_text(object), "name=origin x=6 y=12 ");
}

// ----- constructors of base classes

struct Engine : introspective::Introspective<Engine> {
    MemDecl(power, int);
    explicit Engine(int p) : power(p) {}
};
struct Radio : introspective::Introspective<Radio> {
    MemDecl(station, std::string) = "news";
};
struct Boat : introspective::Introspective<Boat, Engine> {
    explicit Boat(int power) : Introspective(power) {}
};
struct Car : introspective::Introspective<Car, Engine, Radio> {
    explicit Car(int power) : Introspective(introspective::Construct(power), introspective::Construct()) {}
};
struct Truck : Engine, Radio {
    INTROSPECTIVE_CLASS(Truck, Engine, Radio);
    MemDecl(load, int) = 0;
    explicit Truck(int power) : Engine(power) {}
};

TEST(Readme, ConstructorsOfBaseClasses)
{
    EXPECT_EQ(Boat(50).power, 50);
    EXPECT_EQ(Car(90).power, 90);
    EXPECT_EQ(Truck(300).power, 300);
    static_assert(introspective::count<Truck> == 3);
}

// ----- a binding that handles overloads and exceptions

struct Machine {
    void* object = nullptr;
    std::vector<int> arguments;
    int result = 0;
    std::string problem;
};
using MachineFn = bool (*)(Machine&);

}  // namespace

template <>
struct introspective::ArgsMarshalling<MachineFn> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(Machine& machine)
    {
        return machine.arguments.size() + (isStatic ? 0 : 1) == sizeof...(Args);
    }
    template <bool isStatic, typename Arg>
    static decltype(auto) FromEmbedded(Machine& machine, std::size_t where)
    {
        if constexpr (std::is_class_v<std::remove_cvref_t<Arg>>)
            return static_cast<Arg>(*static_cast<std::remove_reference_t<Arg>*>(machine.object));
        else
            return machine.arguments[where - (isStatic ? 0 : 1)];
    }
    template <typename R>
    static bool ToEmbedded(Machine& machine, R value)
    {
        machine.result = value;
        return true;
    }
    static bool ToEmbedded(Machine&) { return true; }

    static bool FailExtracted(Machine& machine, introspective::Refusal const& refusal)
    {
        machine.problem = "no form of " + std::string(refusal.Name) + " fits, possible:";
        for (std::size_t i = 0; i < refusal.FormCount; ++i)
            machine.problem += " " + std::string(refusal.Forms[i]);
        return false;
    }
    static bool HandleException(Machine& machine, std::exception_ptr exception)
    {
        try {
            std::rethrow_exception(exception);
        } catch (std::exception const& error) {
            machine.problem = error.what();
        } catch (...) {
            machine.problem = "unknown exception";
        }
        return false;
    }
    template <typename Arg>
    static constexpr introspective::Text NameOfType() { return "number"; }
};

namespace {

struct Counter : introspective::Introspective<Counter> {
    MemDeclReadonly(value, int) = 0;
    FnDecl(add, () -> int) { return ++value; }
    FnDecl(add, (int n) -> int)
    {
        if (n < 0)
            throw std::invalid_argument("only forwards");
        return value += n;
    }
};

constexpr auto functions = introspective::DispatchedFns<MachineFn>(Counter::GetMembers());
static_assert(functions.size() == 2 && functions[0].Name == "value" && functions[1].Name == "add");

TEST(Readme, OverloadsAndExceptions)
{
    Counter counter;
    Machine machine{&counter, {}, 0, {}};
    EXPECT_TRUE(functions[1].Fn(machine));
    machine.arguments.assign(1, 5);
    EXPECT_TRUE(functions[1].Fn(machine));
    EXPECT_EQ(machine.result, 6);
    machine.arguments = {5, 6};
    EXPECT_FALSE(functions[1].Fn(machine));
    EXPECT_EQ(machine.problem, "no form of add fits, possible: add() add(number)");
    machine.arguments.assign(1, -1);
    EXPECT_FALSE(functions[1].Fn(machine));
    EXPECT_EQ(machine.problem, "only forwards");
}

}  // namespace
