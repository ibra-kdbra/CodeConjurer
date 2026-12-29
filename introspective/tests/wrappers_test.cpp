// Functions for scripts, tested with a small script machine: a list of arguments and a result.
#include <introspective.h>

#include <any>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include <gtest/gtest.h>

using namespace std::literals;
using introspective::All;
using introspective::count;
using introspective::DispatchedFns;
using introspective::MarshalledFns;
using introspective::MarshallFn;
using introspective::Refusal;
using introspective::Text;
using introspective::UncallableNames;

namespace {

struct Machine {
    std::vector<std::any> arguments;  // for a member function the first one is a pointer to the object
    std::any result;
    std::vector<std::string> log;

    std::string logged()
    {
        std::string all;
        for (std::string const& line : log)
            all += (all.empty() ? "" : "; ") + line;
        log.clear();
        return all;
    }
};

// What the machine accepts for a parameter: a value of exactly this type, or a pointer to an object.
template <class Argument>
bool fits(std::any const& value)
{
    using Type = std::remove_cvref_t<Argument>;
    return value.type() == typeid(Type) || value.type() == typeid(Type*);
}

template <class Argument>
decltype(auto) read(std::any& value)
{
    using Type = std::remove_cvref_t<Argument>;
    if constexpr (std::is_copy_constructible_v<Type> && !std::is_lvalue_reference_v<Argument>) {
        if (Type** const pointer = std::any_cast<Type*>(&value))
            return Type(**pointer);
        return Type(std::any_cast<Type&>(value));
    } else if constexpr (std::is_lvalue_reference_v<Argument>) {
        if (Type** const pointer = std::any_cast<Type*>(&value))
            return static_cast<Type&>(**pointer);
        if constexpr (std::is_copy_constructible_v<Type>)
            return static_cast<Type&>(std::any_cast<Type&>(value));
        else
            throw std::logic_error("no pointer");
    } else {
        return static_cast<Type&&>(*std::any_cast<Type*>(value));
    }
}

}  // namespace

// The five functions that every binding has. The result is a number, as for Lua.
using Plain = int (*)(Machine&);
template <>
struct introspective::ArgsMarshalling<Plain> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(Machine& machine)
    {
        machine.log.push_back("prepare " + std::to_string(sizeof...(Args)) + (isStatic ? " static" : ""));
        if (machine.arguments.size() != sizeof...(Args))
            return false;
        [[maybe_unused]] std::size_t position = 0;
        return (true && ... && fits<Args>(machine.arguments[position++]));
    }
    template <bool isStatic, typename Arg>
    static decltype(auto) FromEmbedded(Machine& machine, std::size_t where)
    {
        machine.log.push_back("read " + std::to_string(where));
        return read<Arg>(machine.arguments.at(where));
    }
    template <typename R>
    static int ToEmbedded(Machine& machine, R value)
    {
        machine.log.push_back("result " + std::string(TypeName<R>()));
        if constexpr (std::is_lvalue_reference_v<R>)
            machine.result = const_cast<std::remove_cvref_t<R>*>(&value);
        else if constexpr (std::is_copy_constructible_v<R>)
            machine.result.emplace<std::remove_cv_t<R>>(std::move(value));
        return 1;
    }
    static int ToEmbedded(Machine& machine)
    {
        machine.log.push_back("no result");
        return 0;
    }
    static int FailExtracted(Machine& machine)
    {
        machine.log.push_back("refused");
        return -1;
    }
};

// The function type has no result, and there are more parameters.
using WithoutResult = void (*)(Machine&, char const*);
template <>
struct introspective::ArgsMarshalling<WithoutResult> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(Machine& machine, char const* text)
    {
        machine.log.push_back("prepare "s + text);
        return machine.arguments.size() == sizeof...(Args);
    }
    template <bool isStatic, typename Arg>
    static decltype(auto) FromEmbedded(Machine& machine, char const*, std::size_t where)
    {
        return read<Arg>(machine.arguments.at(where));
    }
    template <typename R>
    static void ToEmbedded(Machine& machine, char const*, R value)
    {
        machine.result = value;
    }
    static void ToEmbedded(Machine&, char const*) {}
    static void FailExtracted(Machine& machine, char const* text) { machine.log.push_back("refused "s + text); }
};

// With all optional functions.
using Complete = std::string (*)(Machine&);
struct Watched {  // knows how many objects exist
    static inline int alive = 0;
    Watched() { ++alive; }
    Watched(Watched const&) { ++alive; }
    Watched& operator=(Watched const&) = default;
    ~Watched() { --alive; }
};
template <>
struct introspective::ArgsMarshalling<Complete> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(Machine& machine)
    {
        if (machine.arguments.size() != sizeof...(Args))
            return false;
        [[maybe_unused]] std::size_t position = 0;
        return (true && ... && fits<Args>(machine.arguments[position++]));
    }
    template <bool isStatic, typename Arg>
    static decltype(auto) FromEmbedded(Machine& machine, std::size_t where)
    {
        if constexpr (std::is_same_v<std::remove_cvref_t<Arg>, int>)
            if (std::any_cast<int>(machine.arguments.at(where)) == 13)
                throw std::out_of_range("unlucky argument");
        return read<Arg>(machine.arguments.at(where));
    }
    template <typename R>
    static std::string ToEmbedded(Machine& machine, R value)
    {
        machine.result = value;
        return "done";
    }
    static std::string ToEmbedded(Machine&) { return "done"; }
    static std::string FailExtracted(Machine& machine, Refusal const& refusal)
    {
        std::string text(refusal.Name);
        text += refusal.IsStatic ? " (static):" : ":";
        for (std::size_t i = 0; i < refusal.FormCount; ++i)
            text += " " + std::string(refusal.Forms[i]);
        machine.log.push_back(text);
        return "refused";
    }
    static std::string HandleException(Machine& machine, std::exception_ptr exception)
    {
        try {
            std::rethrow_exception(exception);
        } catch (std::exception const& error) {
            machine.log.push_back(error.what());
        } catch (...) {
            machine.log.push_back("something");
        }
        return "exception";
    }
    static std::string Finish(Machine& machine, std::string result)
    {
        machine.log.push_back("alive " + std::to_string(Watched::alive));
        return "finished " + result;
    }
    template <typename Arg>
    static constexpr Text NameOfType()
    {
        using Type = std::remove_cvref_t<Arg>;
        return std::is_arithmetic_v<Type> ? Text("number") : std::is_same_v<Type, std::string> ? Text("text") : TypeName<Type>();
    }
};

namespace {

template <class Sig, std::size_t Count, class... Arguments>
auto run(Machine& machine, std::array<introspective::MarshalledFn<Sig>, Count> const& functions,
         std::string_view erased, Arguments... arguments)
{
    machine.arguments.clear();
    (machine.arguments.emplace_back(std::move(arguments)), ...);
    machine.result.reset();
    for (auto const& function : functions)
        if (function.ErasedSig == erased)
            return function.Fn(machine);
    throw std::logic_error("no function " + std::string(erased));
}

template <class Sig, std::size_t Count, class... Arguments>
auto run_by_name(Machine& machine, std::array<introspective::DispatchedFn<Sig>, Count> const& functions,
                 std::string_view name, Arguments... arguments)
{
    machine.arguments.clear();
    (machine.arguments.emplace_back(std::move(arguments)), ...);
    machine.result.reset();
    for (auto const& function : functions)
        if (function.Name == name)
            return function.Fn(machine);
    throw std::logic_error("no function " + std::string(name));
}

struct Thermostat : introspective::Introspective<Thermostat> {
    MemDeclReadwrite(target, double);
    MemDeclReadonly(current, double);
    MemDecl(serial, int);
    MemDeclReadwrite(static units, int);
    FnDecl(step, (double by) -> double) { return target += by; }
    FnDecl(step, () -> double) { return target += 0.5; }
    FnDecl(static clamp, (double v, double low, double high) -> double) { return v < low ? low : v > high ? high : v; }
    FnDecl(heating, () const -> bool) { return current < target; }
    FnDecl(reset, () -> void) { target = 20; }
    Thermostat() : target(20), current(18), serial(7) {}
};
int Thermostat::units = 1;

constexpr auto functions = MarshalledFns<Plain>(Thermostat::GetMembers());

constexpr bool is_as_expected(std::size_t index, Text name, Text arity, Text erased, bool is_static)
{
    auto const& function = functions[index];
    return function.Name == name && function.ArityString == arity && function.ErasedSig == erased &&
           function.IsStatic == is_static;
}
static_assert(sizeof(Thermostat) == 24);
static_assert(functions.size() == 10);
static_assert(is_as_expected(0, "target", "", "target", false) && is_as_expected(1, "current", "", "current", false));
static_assert(is_as_expected(2, "units", "", "units", true) && is_as_expected(3, "step", "(_)", "step(_)", false));
static_assert(is_as_expected(4, "step", "()", "step()", false));
static_assert(is_as_expected(5, "clamp", "(_,_,_)", "clamp(_,_,_)", true));
static_assert(is_as_expected(6, "heating", "()", "heating()", false));
static_assert(is_as_expected(7, "reset", "()", "reset()", false));
static_assert(is_as_expected(8, "target=", "(_)", "target=(_)", false));
static_assert(is_as_expected(9, "units=", "(_)", "units=(_)", true));

TEST(Wrappers, CallFunctionsAndVariables)
{
    Machine machine;
    Thermostat object;
    EXPECT_EQ(run(machine, functions, "step(_)", &object, 2.5), 1);
    EXPECT_EQ(std::any_cast<double>(machine.result), 22.5);
    EXPECT_EQ(machine.logged(), "prepare 2; read 0; read 1; result double");
    EXPECT_EQ(run(machine, functions, "step()", &object), 1);
    EXPECT_EQ(object.target, 23);
    EXPECT_EQ(machine.logged(), "prepare 1; read 0; result double");
    EXPECT_EQ(run(machine, functions, "clamp(_,_,_)", 30.0, 5.0, 25.0), 1);
    EXPECT_EQ(std::any_cast<double>(machine.result), 25);
    EXPECT_EQ(machine.logged(), "prepare 3 static; read 0; read 1; read 2; result double");
    EXPECT_EQ(run(machine, functions, "reset()", &object), 0);
    EXPECT_EQ(object.target, 20);
    EXPECT_EQ(machine.logged(), "prepare 1; read 0; no result");
    EXPECT_EQ(run(machine, functions, "target", &object), 1);
    EXPECT_EQ(std::any_cast<double>(machine.result), 20);
    EXPECT_EQ(machine.logged(), "prepare 1; read 0; result double");
    EXPECT_EQ(run(machine, functions, "target=(_)", &object, 25.0), 1);
    EXPECT_EQ(std::any_cast<double>(machine.result), 25);  // a setter returns the new value
    EXPECT_EQ(object.target, 25);
    EXPECT_EQ(run(machine, functions, "units=(_)", 4), 1);
    EXPECT_EQ(Thermostat::units, 4);
    EXPECT_EQ(run(machine, functions, "units"), 1);
    EXPECT_EQ(std::any_cast<int>(machine.result), 4);
}

TEST(Wrappers, RefusedCallsReadNothingAndCallNothing)
{
    Machine machine;
    Thermostat object;
    EXPECT_EQ(run(machine, functions, "step(_)", &object), -1);
    EXPECT_EQ(machine.logged(), "prepare 2; refused");
    EXPECT_EQ(run(machine, functions, "step(_)", &object, "text"s), -1);
    EXPECT_EQ(run(machine, functions, "target=(_)", &object, "text"s), -1);
    EXPECT_EQ(object.target, 20);
    machine.log.clear();

    constexpr auto without_result = MarshalledFns<WithoutResult>(Thermostat::GetMembers());
    static_assert(without_result.size() == 10);
    machine.arguments = {&object, 1.0, 2.0};
    without_result[3].Fn(machine, "x");  // step(_) with one argument too many
    EXPECT_EQ(machine.logged(), "prepare x; refused x");
    EXPECT_EQ(object.target, 20);
    machine.arguments = {&object};
    without_result[7].Fn(machine, "y");
    EXPECT_EQ(machine.logged(), "prepare y");
    machine.arguments = {&object, 1.0};
    without_result[3].Fn(machine, "z");
    EXPECT_EQ(object.target, 21);
    EXPECT_EQ(std::any_cast<double>(machine.result), 21);
}

// ----- many arguments, copies, types that can only be moved

struct Tracked {
    static inline int copies = 0, moves = 0;
    int number = 0;
    Tracked() = default;
    explicit Tracked(int n) : number(n) {}
    Tracked(Tracked const& other) : number(other.number) { ++copies; }
    Tracked(Tracked&& other) noexcept : number(other.number) { other.number = -1, ++moves; }
    Tracked& operator=(Tracked const& other)
    {
        number = other.number;
        ++copies;
        return *this;
    }
    Tracked& operator=(Tracked&& other) noexcept
    {
        number = std::exchange(other.number, -1);
        ++moves;
        return *this;
    }
};
struct MoveOnly {
    std::unique_ptr<int> number;
};
struct Immovable {
    int number = 5;
    Immovable() = default;
    Immovable(Immovable&&) = delete;
};

struct Values : introspective::Introspective<Values> {
    MemDeclReadwrite(tracked, Tracked);
    MemDeclReadwrite(only, MoveOnly);
    MemDeclReadonly(fixed, Immovable);
    MemDeclReadwrite(text, std::string);
    FnDecl(by_value, (Tracked t) -> int) { return t.number; }
    FnDecl(by_reference, (Tracked & t) -> int) { return ++t.number; }
    FnDecl(by_constant_reference, (Tracked const& t) -> int) { return t.number; }
    FnDecl(by_moving, (Tracked && t) -> int)
    {
        Tracked const taken = std::move(t);
        return taken.number;
    }
    FnDecl(takes_move_only, (MoveOnly m) -> int) { return *m.number; }
    FnDecl(gives_move_only, () -> MoveOnly) { return {std::make_unique<int>(7)}; }
    FnDecl(gives_value, () -> Tracked) { return Tracked(8); }
    FnDecl(gives_reference, () -> Tracked&) { return tracked; }
    FnDecl(gives_constant_reference, () const -> Tracked const&) { return tracked; }
    FnDecl(gives_immovable, () -> Immovable&) { return fixed; }
    FnDecl(static six, (int a, int b, int c, int d, int e, int f) -> std::string)
    {
        return std::to_string(a) + std::to_string(b) + std::to_string(c) + std::to_string(d) + std::to_string(e) +
               std::to_string(f);
    }
};
constexpr auto value_functions = MarshalledFns<Plain>(Values::GetMembers());

int copies_and_moves()
{
    return 10 * std::exchange(Tracked::copies, 0) + std::exchange(Tracked::moves, 0);
}

TEST(Wrappers, ReadArgumentsFromTheFirstToTheLast)
{
    Machine machine;
    run(machine, value_functions, "six(_,_,_,_,_,_)", 1, 2, 3, 4, 5, 6);
    EXPECT_EQ(std::any_cast<std::string>(machine.result), "123456");
    EXPECT_EQ(machine.logged(), "prepare 6 static; read 0; read 1; read 2; read 3; read 4; read 5; result std::string");
}

TEST(Wrappers, CopyOnlyWhereTheBindingDoes)
{
    Machine machine;
    Values object;
    Tracked argument(5);
    copies_and_moves();
    run(machine, value_functions, "by_reference(_)", &object, &argument);
    EXPECT_EQ(argument.number, 6);
    EXPECT_EQ(copies_and_moves(), 0);
    run(machine, value_functions, "by_constant_reference(_)", &object, &argument);
    EXPECT_EQ(copies_and_moves(), 0);
    run(machine, value_functions, "by_value(_)", &object, &argument);
    EXPECT_EQ(std::any_cast<int>(machine.result), 6);
    EXPECT_EQ(copies_and_moves(), 11);  // copied by FromEmbedded, moved into the parameter
    run(machine, value_functions, "by_moving(_)", &object, &argument);
    EXPECT_EQ(copies_and_moves(), 11);

    run(machine, value_functions, "gives_value()", &object);
    EXPECT_EQ(copies_and_moves(), 1);  // moved by ToEmbedded
    object.tracked.number = 9;
    run(machine, value_functions, "gives_reference()", &object);
    EXPECT_EQ(std::any_cast<Tracked*>(machine.result), &object.tracked);
    run(machine, value_functions, "gives_constant_reference()", &object);
    EXPECT_EQ(std::any_cast<Tracked*>(machine.result), &object.tracked);
    run(machine, value_functions, "tracked", &object);
    EXPECT_EQ(std::any_cast<Tracked*>(machine.result), &object.tracked);
    EXPECT_EQ(copies_and_moves(), 0);
    run(machine, value_functions, "tracked=(_)", &object, &argument);
    EXPECT_EQ(object.tracked.number, 6);
    EXPECT_EQ(copies_and_moves(), 11);
}

TEST(Wrappers, TypesThatCanOnlyBeMoved)
{
    Machine machine;
    Values object;
    MoveOnly argument{std::make_unique<int>(3)};
    EXPECT_EQ(run(machine, value_functions, "takes_move_only(_)", &object, &argument), 1);
    EXPECT_EQ(std::any_cast<int>(machine.result), 3);
    EXPECT_EQ(run(machine, value_functions, "gives_move_only()", &object), 1);
    argument.number = std::make_unique<int>(4);
    EXPECT_EQ(run(machine, value_functions, "only=(_)", &object, &argument), 1);
    EXPECT_EQ(*object.only.number, 4);
    EXPECT_EQ(std::any_cast<MoveOnly*>(machine.result), &object.only);
    EXPECT_EQ(argument.number, nullptr);
    EXPECT_EQ(run(machine, value_functions, "gives_immovable()", &object), 1);
    EXPECT_EQ(run(machine, value_functions, "fixed", &object), 1);
    EXPECT_EQ(std::any_cast<Immovable*>(machine.result), &object.fixed);
}

// ----- what is offered

struct Selection : introspective::Introspective<Selection> {
    FnDecl(plain, () -> int) { return 1; }
    FnDecl(repeat, template(typename T), (T t) -> T) { return t; }
    FnDecl(printf, (char const*, ...) -> int) { return 2; }
    FnDecl(on_rvalue, () && -> int) { return 3; }
    FnDecl(on_lvalue, () & -> int) { return 4; }
    FnDecl(on_constant_lvalue, () const& noexcept -> int) { return 5; }
    FnDecl(changing, () volatile -> int) { return 6; }
    MemDecl(hidden, int) = 7;
    MemDeclWriteonly(written, int) = 8;
    MemDeclReadonly(static constexpr limit, int) = 9;
    MemDeclReadonly(list, int[3]) = {10, 11, 12};
    MemDeclReadwrite(bits, int) : 4 = 3;
    FnDeclGetter(watts, () const -> double) { return power; }
    FnDeclSetter(watts, (double w) -> void) { power = w; }
    FnDeclGetter(static size, () -> int) { return 13; }
    INTROSPECTIVE_NOTE(introspective::As<"title">, introspective::Doc<"what it is called">);
    MemDeclReadwrite(name, std::string);
    INTROSPECTIVE_NOTE(introspective::As<"number">);
    FnDecl(to_int, () const -> int) { return 14; }
    double power = 60;

private:
    MemDeclReadwrite(secret, int) = 1;
    INTROSPECTIVE_NOTE(introspective::Offered);
    MemDeclReadwrite(offered, int) = 2;
};
constexpr auto selected = MarshalledFns<Plain>(Selection::GetMembers());
constexpr auto selected_of_all = MarshalledFns<Plain>(Selection::GetMembers<All>());

template <std::size_t Count>
std::string names_of(std::array<introspective::MarshalledFn<Plain>, Count> const& list)
{
    std::string names;
    for (auto const& function : list)
        names += std::string(function.ErasedSig) + " ";
    return names;
}
static_assert(UncallableNames(Selection::GetMembers()) == std::array<Text, 3>{"repeat", "printf", "on_rvalue"});
static_assert(UncallableNames(Thermostat::GetMembers()).empty());

TEST(Wrappers, OnlyCallableAndOfferedMembers)
{
    EXPECT_EQ(names_of(selected), "plain() on_lvalue() on_constant_lvalue() changing() limit list bits watts size title "
                                  "number() written=(_) bits=(_) watts=(_) title=(_) ");
    EXPECT_EQ(names_of(selected_of_all), "plain() on_lvalue() on_constant_lvalue() changing() limit list bits watts "
                                         "size title number() offered written=(_) bits=(_) watts=(_) title=(_) "
                                         "offered=(_) ");
    Machine machine;
    Selection object;
    EXPECT_EQ(run(machine, selected, "on_constant_lvalue()", &object), 1);
    EXPECT_EQ(std::any_cast<int>(machine.result), 5);
    EXPECT_EQ(run(machine, selected, "changing()", &object), 1);
    EXPECT_EQ(run(machine, selected, "watts=(_)", &object, 40.0), 0);  // the setter has no result
    EXPECT_EQ(object.power, 40);
    run(machine, selected, "watts", &object);
    EXPECT_EQ(std::any_cast<double>(machine.result), 40);
    run(machine, selected, "bits=(_)", &object, 5);
    EXPECT_EQ(object.bits, 5);
    run(machine, selected, "bits", &object);
    EXPECT_EQ(std::any_cast<int>(machine.result), 5);
    run(machine, selected_of_all, "offered=(_)", &object, 6);
    EXPECT_EQ(std::any_cast<int>(machine.result), 6);
}

// ----- classes with bases: the object is always one of the asked class

struct First : introspective::Introspective<First> {
    MemDecl(padding, long) = 1;
};
struct Second : introspective::Introspective<Second> {
    MemDeclReadwrite(value, int) = 2;
    FnDecl(address, () const -> void const*) { return this; }
    FnDecl(add, (int a) noexcept -> int) { return value += a; }
};
struct Both : introspective::Introspective<Both, First, Second> {
    FnDecl(add, (int a, int b) -> int) { return value += a * b; }
};

TEST(Wrappers, FunctionsOfTheSecondBase)
{
    constexpr auto list = MarshalledFns<Plain>(Both::GetMembers());
    Machine machine;
    Both object;
    EXPECT_EQ(run(machine, list, "address()", &object), 1);
    EXPECT_EQ(std::any_cast<void const*>(machine.result), static_cast<Second*>(&object));
    EXPECT_EQ(run(machine, list, "add(_)", &object, 5), 1);
    EXPECT_EQ(object.value, 7);
    EXPECT_EQ(run(machine, list, "value=(_)", &object, 5), 1);
    EXPECT_EQ(object.value, 5);
    EXPECT_EQ(run(machine, list, "add(_,_)", &object, 5, 6), 1);
    EXPECT_EQ(object.value, 35);
    // An object of the second base alone is no argument for these functions.
    Second second;
    EXPECT_EQ(run(machine, list, "add(_)", &second, 5), -1);
}

// ----- overloads

struct Overloads : introspective::Introspective<Overloads> {
    FnDecl(twice, (int a) -> std::string) { return "int " + std::to_string(2 * a); }
    FnDecl(twice, (std::string a) -> std::string) { return "text " + a + a; }
    FnDecl(static twice, (int a, int b) -> std::string) { return "static " + std::to_string(a * b); }
    FnDecl(static alone, (Overloads const& o, double const&, std::string_view) -> int) { return o.value; }
    MemDeclReadwrite(value, int) = 3;
    FnDecl(throws, (Watched const&, Watched) -> int) { throw std::runtime_error("thrown " + std::to_string(Watched::alive)); }
    FnDecl(throws, (int) -> int) { throw 5; }
    FnDecl(watched, (Watched) -> int) { return Watched::alive; }
};
constexpr auto by_name = DispatchedFns<Complete>(Overloads::GetMembers());
static_assert(by_name.size() == 6);
static_assert(by_name[0].Name == "twice" && by_name[0].FormCount == 3 && !by_name[0].IsStatic && !by_name[0].IsProperty);
static_assert(by_name[0].Forms[0] == "twice(number)" && by_name[0].Forms[1] == "twice(text)");
static_assert(by_name[0].Forms[2] == "twice(number, number)");
static_assert(by_name[1].Name == "alone" && by_name[1].IsStatic && by_name[1].FormCount == 1);
static_assert(by_name[2].Name == "value" && by_name[2].IsProperty && by_name[2].Forms[0] == "value");
static_assert(by_name[5].Name == "value=" && by_name[5].IsProperty && by_name[5].Forms[0] == "value = number");

TEST(Dispatch, TheFirstFormThatFitsIsCalled)
{
    Machine machine;
    Overloads object;
    EXPECT_EQ(run_by_name(machine, by_name, "twice", &object, 21), "finished done");
    EXPECT_EQ(std::any_cast<std::string>(machine.result), "int 42");
    EXPECT_EQ(run_by_name(machine, by_name, "twice", &object, "21"s), "finished done");
    EXPECT_EQ(std::any_cast<std::string>(machine.result), "text 2121");
    EXPECT_EQ(run_by_name(machine, by_name, "twice", 3, 4), "finished done");
    EXPECT_EQ(std::any_cast<std::string>(machine.result), "static 12");
    machine.log.clear();
    EXPECT_EQ(run_by_name(machine, by_name, "twice", &object, 2.5), "finished refused");
    EXPECT_EQ(machine.logged(), "twice: twice(number) twice(text) twice(number, number); alive 0");
    EXPECT_EQ(run_by_name(machine, by_name, "alone"), "finished refused");
    EXPECT_EQ(machine.logged(),
              "alone (static): alone((anonymous namespace)::Overloads, number, std::string_view); alive 0");
    EXPECT_EQ(run_by_name(machine, by_name, "value=", &object, 8), "finished done");
    EXPECT_EQ(object.value, 8);
    EXPECT_EQ(run_by_name(machine, by_name, "value=", &object, "8"s), "finished refused");
    EXPECT_EQ(machine.logged(), "alive 0; value=: value = number; alive 0");
}

TEST(Dispatch, ExceptionsGoToTheBinding)
{
    Machine machine;
    Overloads object;
    {
        Watched watched;
        EXPECT_EQ(run_by_name(machine, by_name, "throws", &object, &watched, &watched), "finished exception");
    }
    machine.arguments.clear();
    // One object of the test, one copy for the argument, one for the parameter. In Finish all copies are gone.
    EXPECT_EQ(machine.logged(), "thrown 3; alive 1");
    EXPECT_EQ(run_by_name(machine, by_name, "throws", &object, 1), "finished exception");
    EXPECT_EQ(machine.logged(), "something; alive 0");
    EXPECT_EQ(run_by_name(machine, by_name, "throws", &object, 13), "finished exception");
    EXPECT_EQ(machine.logged(), "unlucky argument; alive 0");
    {
        Watched watched;
        EXPECT_EQ(run_by_name(machine, by_name, "watched", &object, &watched), "finished done");
        EXPECT_EQ(std::any_cast<int>(machine.result), 3);
        EXPECT_EQ(machine.logged(), "alive 1");
    }
}

TEST(Dispatch, WithoutHandleExceptionTheExceptionGoesOn)
{
    Machine machine;
    Overloads object;
    constexpr auto list = DispatchedFns<Plain>(Overloads::GetMembers());
    EXPECT_THROW(run_by_name(machine, list, "throws", &object, 1), int);
}

// ----- single functions

int free_function(int a, std::string const& b) noexcept { return a * int(b.size()); }
void nothing() {}

TEST(Wrappers, SingleFunctions)
{
    Machine machine;
    constexpr Plain wrapper = MarshallFn<Plain, &free_function>();
    constexpr Plain without_result = MarshallFn<Plain, &nothing>();
    EXPECT_EQ(without_result(machine), 0);
    EXPECT_EQ(machine.logged(), "prepare 0 static; no result");
    machine.log.clear();
    machine.arguments = {3, "four"s};
    EXPECT_EQ(wrapper(machine), 1);
    EXPECT_EQ(std::any_cast<int>(machine.result), 12);
    EXPECT_EQ(machine.logged(), "prepare 2 static; read 0; read 1; result int");
    machine.arguments = {3};
    EXPECT_EQ(wrapper(machine), -1);

    machine.arguments = {};
    EXPECT_EQ((MarshallFn<Complete, &free_function>()(machine)), "finished refused");
    machine.log.pop_back();
    EXPECT_EQ(machine.log.back(), "free_function (static): free_function(number, text)");

    Thermostat object;
    machine.arguments = {&object};
    EXPECT_EQ((MarshallFn<Plain, &Thermostat::reset>()(machine)), 0);
    EXPECT_EQ(object.target, 20);
}

// ----- classes that are described from outside

struct Point {
    double x = 1, y = 2;
    double scaled(double by) const { return by * (x + y); }
    int scaled(std::string const& by) const { return int(by.size()); }
};

}  // namespace

INTROSPECT(Point, (x, introspective::As<"left">), y, (scaled, double(double) const),
           (scaled, int(std::string const&) const));

namespace {

TEST(Wrappers, ClassesDescribedFromOutside)
{
    constexpr auto list = MarshalledFns<Plain>(introspective::members<Point>());
    static_assert(list.size() == 6);
    EXPECT_EQ(names_of(list), "left y scaled(_) scaled(_) left=(_) y=(_) ");
    Machine machine;
    Point point;
    run_by_name(machine, DispatchedFns<Plain>(introspective::members<Point>()), "scaled", &point, "four"s);
    EXPECT_EQ(std::any_cast<int>(machine.result), 4);
    run(machine, list, "left=(_)", &point, 5.0);
    EXPECT_EQ(point.x, 5);
}

}  // namespace

// ----- classes while the program runs, constructors

namespace {

struct Vehicle : introspective::Introspective<Vehicle> {
    MemDecl(wheels, int) = 0;
};
struct Engine : introspective::Introspective<Engine> {
    MemDecl(power, int);
    explicit Engine(int p) : power(p) {}
    virtual ~Engine() = default;
    Watched watched;
};
struct Car : introspective::Introspective<Car, Vehicle, Engine> {
    explicit Car(int p) : Introspective(introspective::Construct(), introspective::Construct(p)) {}
    Car(int p, int w) : Car(p) { wheels = w; }
};
struct Hidden : private Vehicle {
    INTROSPECTIVE_CLASS(Hidden, Vehicle);
};
struct Left : introspective::Introspective<Left, Vehicle> {};
struct Right : introspective::Introspective<Right, Vehicle> {};
struct Twofold : introspective::Introspective<Twofold, Left, Right> {};

TEST(RuntimeClasses, LeadToTheBaseObjects)
{
    using introspective::RuntimeClassOf;
    Car car(5);
    void* const address = &car;
    EXPECT_EQ(RuntimeClassOf<Car>.Name, "Car");
    EXPECT_EQ(RuntimeClassOf<Car>.ToBase(address, &RuntimeClassOf<Car>), &car);
    EXPECT_EQ(RuntimeClassOf<Car>.ToBase(address, &RuntimeClassOf<Vehicle>), static_cast<Vehicle*>(&car));
    EXPECT_EQ(RuntimeClassOf<Car>.ToBase(address, &RuntimeClassOf<Engine>), static_cast<Engine*>(&car));
    // One of the two bases does not lie at the start of the object.
    EXPECT_NE(RuntimeClassOf<Car>.ToBase(address, &RuntimeClassOf<Vehicle>),
              RuntimeClassOf<Car>.ToBase(address, &RuntimeClassOf<Engine>));
    EXPECT_EQ(RuntimeClassOf<Car>.ToBase(address, &RuntimeClassOf<Thermostat>), nullptr);
    Vehicle vehicle;
    EXPECT_EQ(RuntimeClassOf<Vehicle>.ToBase(&vehicle, &RuntimeClassOf<Car>), nullptr);
    Hidden hidden;
    EXPECT_EQ(RuntimeClassOf<Hidden>.ToBase(&hidden, &RuntimeClassOf<Vehicle>), nullptr);
    static_assert(std::is_same_v<introspective::ClassAndBases<Car>, introspective::TypeList<Car, Vehicle, Engine>>);
    EXPECT_TRUE(RuntimeClassOf<Engine>.HasVirtualDestructor);
    EXPECT_FALSE(RuntimeClassOf<Vehicle>.HasVirtualDestructor);
    Twofold twofold;  // has two vehicles, so there is no answer
    EXPECT_EQ(RuntimeClassOf<Twofold>.ToBase(&twofold, &RuntimeClassOf<Vehicle>), nullptr);
    EXPECT_EQ(RuntimeClassOf<Twofold>.ToBase(&twofold, &RuntimeClassOf<Right>), static_cast<Right*>(&twofold));
}

TEST(RuntimeClasses, DestroyAndShare)
{
    using introspective::RuntimeClassOf;
    int const before = Watched::alive;
    RuntimeClassOf<Car>.Destroy(new Car(1));
    EXPECT_EQ(Watched::alive, before);
    {
        std::shared_ptr<void> const shared = RuntimeClassOf<Car>.Share(new Car(1));
        EXPECT_EQ(Watched::alive, before + 1);
    }
    EXPECT_EQ(Watched::alive, before);
}

// Gives the created object to the machine.
using Creating = int (*)(Machine&, int);
}  // namespace

template <>
struct introspective::ArgsMarshalling<Creating> : introspective::ArgsMarshalling<Plain> {
    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(Machine& machine, int)
    {
        return ArgsMarshalling<Plain>::PrepareExtraction<isStatic, Args...>(machine);
    }
    template <bool isStatic, typename Arg>
    static decltype(auto) FromEmbedded(Machine& machine, int, std::size_t where)
    {
        return read<Arg>(machine.arguments.at(where));
    }
    template <typename R>  // std::unique_ptr<Class>
    static int ToEmbedded(Machine& machine, int, R value)
    {
        machine.result = std::shared_ptr<typename R::element_type>(std::move(value));
        return 1;
    }
    static int FailExtracted(Machine& machine, int, Refusal const& refusal)
    {
        machine.log.clear();
        for (std::size_t i = 0; i < refusal.FormCount; ++i)
            machine.log.push_back(std::string(refusal.Forms[i]));
        return -1;
    }
};

namespace {

TEST(Constructors, AreWrappedLikeFunctions)
{
    constexpr Creating create = introspective::MarshallConstructors<Creating, Car, Car(int), Car(int, int)>();
    Machine machine;
    machine.arguments = {4, 6};
    EXPECT_EQ(create(machine, 0), 1);
    EXPECT_EQ(std::any_cast<std::shared_ptr<Car>>(machine.result)->wheels, 6);
    EXPECT_EQ(std::any_cast<std::shared_ptr<Car>>(machine.result)->power, 4);
    machine.arguments = {4};
    EXPECT_EQ(create(machine, 0), 1);
    EXPECT_EQ(std::any_cast<std::shared_ptr<Car>>(machine.result)->wheels, 0);
    machine.arguments = {};
    EXPECT_EQ(create(machine, 0), -1);
    EXPECT_EQ(machine.logged(), "Car(int); Car(int, int)");
}

// ----- hidden and overridden members in the list with one function for each name

struct Under : introspective::Introspective<Under> {
    MemDeclReadwrite(value, int) = 1;
    MemDeclReadwrite(part, Thermostat);
    FnDecl(virtual f, () const -> int) { return 1; }
    FnDecl(g, () const -> int) { return 1; }
    virtual ~Under() = default;
};
struct Over : introspective::Introspective<Over, Under> {
    FnDecl(value, () const -> int) { return 2; }  // hides the variable of the base class
    FnDecl(f, () const -> int) override { return 2; }
    FnDecl(g, (int) const -> int) { return 2; }
};
constexpr auto over = DispatchedFns<Plain>(Over::GetMembers());
static_assert(over[0].Name == "value" && !over[0].IsProperty && over[0].FormCount == 1);
static_assert(over[1].Name == "f" && over[1].FormCount == 1);
static_assert(over[2].Name == "g" && over[2].FormCount == 2);
static_assert(over[3].Name == "part" && over[3].FormCount == 1);

// A variable hides the other one completely: what is written has to be what is read.
struct Lower : introspective::Introspective<Lower> {
    MemDeclReadwrite(both, int) = 1;
    MemDeclReadonly(split, int) = 2;
    MemDeclReadwrite(property, int) = 3;
    MemDeclReadwrite(unseen, int) = 4;
    FnDeclGetter(volume, () const -> int) { return 5; }
    FnDeclSetter(volume, (int) -> void) {}
};
struct Upper : introspective::Introspective<Upper, Lower> {
    MemDeclReadonly(both, int) = 11;
    MemDeclWriteonly(split, int) = 12;
    FnDeclGetter(property, () const -> int) { return 13; }
    MemDecl(unseen, int) = 14;  // no member for scripts, so it hides nothing from them
    FnDeclGetter(volume, () const -> int) { return 15; }
};
template <class Class>
std::string names_by_name()
{
    std::string names;
    for (auto const& function : DispatchedFns<Plain>(introspective::members<Class>()))
        names += std::string(function.Name) + "/" + std::to_string(function.FormCount) + " ";
    return names;
}
TEST(Dispatch, AVariableIsHiddenCompletely)
{
    EXPECT_EQ(names_by_name<Upper>(), "both/1 property/1 volume/1 unseen/1 split=/1 unseen=/1 volume=/1 ");
    Machine machine;
    Upper object;
    run_by_name(machine, DispatchedFns<Plain>(Upper::GetMembers()), "both", &object);
    EXPECT_EQ(std::any_cast<int>(machine.result), 11);
    EXPECT_THROW(run_by_name(machine, DispatchedFns<Plain>(Upper::GetMembers()), "both=", &object, 5), std::logic_error);
    static_assert(DispatchedFns<Plain>(introspective::MemberList<>()).empty());
}

TEST(Dispatch, DerivedClassesHideMembersOfTheirBases)
{
    Machine machine;
    Over object;
    run_by_name(machine, over, "value", &object);
    EXPECT_EQ(std::any_cast<int>(machine.result), 2);
    run_by_name(machine, over, "f", &object);
    EXPECT_EQ(std::any_cast<int>(machine.result), 2);
    run_by_name(machine, over, "g", &object);
    EXPECT_EQ(std::any_cast<int>(machine.result), 1);
    run_by_name(machine, over, "part", &object);
    EXPECT_EQ(std::any_cast<Thermostat*>(machine.result), &object.part);
}

}  // namespace
