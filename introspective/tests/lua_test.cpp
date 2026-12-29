// The binding for Lua 5.4. Each test runs scripts and compares what they print, or the text of the error.
#include <introspective_lua.h>

#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include <gtest/gtest.h>

using namespace std::literals;
namespace lua = introspective::lua;

namespace {

int alive = 0;  // objects of all classes that count themselves
struct Counted {
    Counted() { ++alive; }
    Counted(Counted const&) { ++alive; }
    Counted& operator=(Counted const&) = default;
    ~Counted() { --alive; }
};

struct Thermostat : introspective::Introspective<Thermostat> {
    MemDeclReadwrite(target, double);
    MemDeclReadonly(current, double);
    MemDecl(serial, int);
    MemDeclReadwrite(static units, int);
    MemDeclWriteonly(password, std::string);
    FnDecl(step, (double by) -> double) { return target += by; }
    FnDecl(static clamp, (double v, double low, double high) -> double) { return v < low ? low : v > high ? high : v; }
    FnDeclGetter(heating, () const -> bool) { return current < target; }
    FnDecl(reset, () -> void) { target = 20; }
    FnDecl(warm, () -> Thermostat&) { return ++target, *this; }
    Thermostat() : Thermostat(20) {}
    explicit Thermostat(double t) : target(t), current(18), serial(7) {}
    Thermostat(double t, std::string p) : Thermostat(t) { password = std::move(p); }
    Counted counted;
};
int Thermostat::units = 1;

class State {
public:
    explicit State(lua_State* state = luaL_newstate()) : L(state)
    {
        luaL_openlibs(L);
        lua_pushlightuserdata(L, this);
        lua_pushcclosure(L, &print, 1);
        lua_setglobal(L, "print");
    }
    ~State() { close(); }
    State(State const&) = delete;

    // The printed lines, or "error: ..." without the position in the script.
    std::string run(std::string const& script)
    {
        output.clear();
        int const top = lua_gettop(L);
        if (luaL_dostring(L, script.c_str())) {
            std::string message = lua_tostring(L, -1);
            std::size_t const start = message.starts_with("[string") ? message.find("]:1: ") : std::string::npos;
            output += "error: " + (start == std::string::npos ? message : message.substr(start + 5));
        }
        lua_settop(L, top);
        return output;
    }
    void close()
    {
        if (L)
            lua_close(std::exchange(L, nullptr));
    }
    operator lua_State*() const { return L; }

private:
    static int print(lua_State* L)
    {
        auto* const self = static_cast<State*>(lua_touserdata(L, lua_upvalueindex(1)));
        int const count = lua_gettop(L);
        for (int i = 1; i <= count; ++i) {
            std::size_t length = 0;
            char const* const text = luaL_tolstring(L, i, &length);
            self->output += (i > 1 ? " " : self->output.empty() ? "" : "\n") + std::string(text, length);
            lua_pop(L, 1);
        }
        return 0;
    }
    lua_State* L;
    std::string output;
};

struct WithThermostat : State {
    WithThermostat() { lua::Register<Thermostat, Thermostat(), Thermostat(double)>(*this); }
};

TEST(Lua, ObjectsFunctionsAndProperties)
{
    WithThermostat state;
    Thermostat::units = 1;
    EXPECT_EQ(state.run("t = Thermostat.new() print(t.target, t.current, t.heating, t.units)"), "20.0 18.0 true 1");
    EXPECT_EQ(state.run("print(t:step(2.5), t.target)"), "22.5 22.5");
    EXPECT_EQ(state.run("t.target = 21 print(t.target)"), "21.0");
    EXPECT_EQ(state.run("print(Thermostat.clamp(30, 5, 25), t.clamp(1, 5, 25))"), "25.0 5.0");
    EXPECT_EQ(state.run("print(select('#', t:reset())) print(t.target)"), "0\n20.0");
    EXPECT_EQ(state.run("print(Thermostat.new(5).target)"), "5.0");
    EXPECT_EQ(state.run("Thermostat.units = 3 print(t.units) t.units = 4 print(Thermostat.units)"), "3\n4");
    EXPECT_EQ(Thermostat::units, 4);
    EXPECT_EQ(state.run("print(Thermostat.step(t, 1))"), "21.0");
    EXPECT_EQ(state.run("t.password = 'secret'"), "");
    EXPECT_EQ(state.run("print(getmetatable(t), getmetatable(Thermostat))"), "Thermostat Thermostat");
    EXPECT_EQ(state.run("print((tostring(t):gsub('0x%x+', 'ADDRESS')))"), "Thermostat: ADDRESS");
}

TEST(Lua, UnknownAndProtectedMembers)
{
    WithThermostat state;
    state.run("t = Thermostat.new()");
    EXPECT_EQ(state.run("t.current = 1"), "error: Thermostat.current: read only");
    EXPECT_EQ(state.run("t.heating = true"), "error: Thermostat.heating: read only");
    EXPECT_EQ(state.run("t.step = print"), "error: Thermostat.step: read only");
    EXPECT_EQ(state.run("print(t.password)"), "error: Thermostat.password: a script can only write this member");
    EXPECT_EQ(state.run("print(t.serial)"), "error: Thermostat.serial: there is no such member");
    EXPECT_EQ(state.run("t.nothing = 1"), "error: Thermostat.nothing: there is no such member");
    EXPECT_EQ(state.run("t:stepp(1)"), "error: Thermostat.stepp: there is no such member");
    EXPECT_EQ(state.run("print(t[1])"), "error: Thermostat: a member has a name, but a number was given");
    EXPECT_EQ(state.run("t[{}] = 1"), "error: Thermostat: a member has a name, but a table was given");
    EXPECT_EQ(state.run("print(Thermostat.target)"), "error: Thermostat.target: only an object has this member");
    EXPECT_EQ(state.run("Thermostat.target = 1"), "error: Thermostat.target: only an object has this member");
    EXPECT_EQ(state.run("Thermostat.new = 1"), "error: Thermostat.new: read only");
    EXPECT_EQ(state.run("print(t.new)"), "error: Thermostat.new: there is no such member");
    EXPECT_EQ(state.run("setmetatable(Thermostat, nil)"), "error: cannot change a protected metatable");
}

TEST(Lua, ArgumentsAreChecked)
{
    WithThermostat state;
    state.run("t = Thermostat.new()");
    EXPECT_EQ(state.run("t:step('x')"), "error: step: argument 1: number expected, got string");
    EXPECT_EQ(state.run("t:step('2')"), "error: step: argument 1: number expected, got string");
    EXPECT_EQ(state.run("t:step(nil)"), "error: step: argument 1: number expected, got nil");
    EXPECT_EQ(state.run("t:step(t)"), "error: step: argument 1: number expected, got Thermostat");
    EXPECT_EQ(state.run("t:step()"), "error: step: 1 argument expected, got 0");
    EXPECT_EQ(state.run("t:step(1, 2)"), "error: step: 1 argument expected, got 2");
    EXPECT_EQ(state.run("t:reset(nil)"), "error: reset: 0 arguments expected, got 1");
    EXPECT_EQ(state.run("Thermostat.clamp(1, 2, true)"), "error: clamp: argument 3: number expected, got boolean");
    EXPECT_EQ(state.run("Thermostat.clamp(1, 2)"), "error: clamp: 3 arguments expected, got 2");
    EXPECT_EQ(state.run("t:clamp(1, 2, 3)"), "error: clamp: 3 arguments expected, got 4 (this function needs no "
                                             "object, so it is called with '.', not with ':')");
    EXPECT_EQ(state.run("t.step(2.5)"), "error: step: the object is missing, write object:step(...)");
    EXPECT_EQ(state.run("t.step()"), "error: step: the object is missing, write object:step(...)");
    EXPECT_EQ(state.run("t.step({}, 1)"), "error: step: the object is missing, write object:step(...)");
    EXPECT_EQ(state.run("t.step(io.stdout, 1)"), "error: step: the object is missing, write object:step(...)");
    EXPECT_EQ(state.run("t.target = 'warm'"), "error: target: number expected, got string");
    EXPECT_EQ(state.run("t.password = 5"), "error: password: string expected, got number");
    EXPECT_EQ(state.run("t.target = nil"), "error: target: number expected, got nil");
    EXPECT_EQ(state.run("Thermostat.new('a')"),
              "error: Thermostat.new: no form of the function fits (string); possible: Thermostat.new(), "
              "Thermostat.new(number)");
    // The position in the script stands in front of the text.
    luaL_dostring(state, "\n\nt:step('x')");
    EXPECT_STREQ(lua_tostring(state, -1), "[string \"...\"]:3: step: argument 1: number expected, got string");
    EXPECT_EQ(state.run("print(t.target)"), "20.0");  // nothing of all this has changed the object
}

// ----- numbers

enum class Colour : unsigned char { Red, Green = 200 };
enum Direction { Left = -1, Right = 1 };

struct Numbers : introspective::Introspective<Numbers> {
    FnDecl(static i8, (std::int8_t n) -> std::int8_t) { return n; }
    FnDecl(static u8, (std::uint8_t n) -> std::uint8_t) { return n; }
    FnDecl(static u16, (unsigned short n) -> unsigned short) { return n; }
    FnDecl(static u32, (std::uint32_t n) -> std::uint32_t) { return n; }
    FnDecl(static i64, (std::int64_t n) -> std::int64_t) { return n; }
    FnDecl(static u64, (std::uint64_t n) -> std::uint64_t) { return n; }
    FnDecl(static f32, (float n) -> float) { return n; }
    FnDecl(static f64, (double n) -> double) { return n; }
    FnDecl(static letter, (char n) -> char) { return n; }
    FnDecl(static yes, (bool n) -> bool) { return n; }
    FnDecl(static colour, (Colour c) -> Colour) { return c; }
    FnDecl(static direction, (Direction d) -> Direction) { return d; }
    FnDecl(static largest, () -> std::uint64_t) { return ~std::uint64_t(0); }
    FnDecl(static by_constant_reference, (int const& n) -> int const&) { return n; }
    FnDecl(static by_moving, (std::string && s) -> std::string&&) { return std::move(s); }
};

TEST(Lua, NumbersHaveToFit)
{
    State state;
    lua::Register<Numbers>(state, "N");
    EXPECT_EQ(state.run("print(N.i8(-128), N.i8(127), N.i8(5.0))"), "-128 127 5");
    EXPECT_EQ(state.run("N.i8(128)"), "error: i8: argument 1: number from -128 to 127 expected, got 128");
    EXPECT_EQ(state.run("N.i8(-129)"), "error: i8: argument 1: number from -128 to 127 expected, got -129");
    EXPECT_EQ(state.run("N.i8(2.5)"), "error: i8: argument 1: whole number expected, got 2.5");
    EXPECT_TRUE(state.run("N.i8(0/0)").starts_with("error: i8: argument 1: whole number expected, got "));
    EXPECT_EQ(state.run("N.i8(math.huge)"), "error: i8: argument 1: whole number expected, got inf");
    EXPECT_EQ(state.run("print(N.u8(0), N.u8(255))"), "0 255");
    EXPECT_EQ(state.run("N.u8(-1)"), "error: u8: argument 1: number from 0 to 255 expected, got -1");
    EXPECT_EQ(state.run("N.u16(65536)"), "error: u16: argument 1: number from 0 to 65535 expected, got 65536");
    EXPECT_EQ(state.run("print(N.u32(4294967295))"), "4294967295");
    EXPECT_EQ(state.run("print(N.i64(math.mininteger), N.i64(math.maxinteger))"),
              "-9223372036854775808 9223372036854775807");
    EXPECT_EQ(state.run("N.i64(2^63)"), "error: i64: argument 1: number from -9223372036854775808 to "
                                        "9223372036854775807 expected, got 9.2233720368548e+18");
    EXPECT_EQ(state.run("N.u64(-1)"),
              "error: u64: argument 1: number from 0 to 9223372036854775807 expected, got -1");
    EXPECT_EQ(state.run("N.largest()"), "error: the number 18446744073709551615 is too large for Lua");
    EXPECT_EQ(state.run("print(N.f32(0.5), N.f64(3), N.f64(1e300), N.f32(math.huge), N.f32(-math.huge))"),
              "0.5 3.0 1e+300 inf -inf");
    EXPECT_EQ(state.run("N.f32(1e300)"), "error: f32: argument 1: smaller number expected, got 1e+300");
    EXPECT_EQ(state.run("local n = N.f64(0/0) print(n ~= n)"), "true");
    EXPECT_EQ(state.run("print(N.letter(65))"), "65");
    EXPECT_EQ(state.run("print(N.yes(true), N.yes(false))"), "true false");
    EXPECT_EQ(state.run("N.yes(1)"), "error: yes: argument 1: boolean expected, got number");
    EXPECT_EQ(state.run("N.yes(nil)"), "error: yes: argument 1: boolean expected, got nil");
    EXPECT_EQ(state.run("print(N.colour(200), N.direction(-1))"), "200 -1");
    EXPECT_EQ(state.run("N.colour(256)"), "error: colour: argument 1: number from 0 to 255 expected, got 256");
    EXPECT_EQ(state.run("print(N.by_constant_reference(4), N.by_moving('moved'))"), "4 moved");
}

// ----- texts, optional values, containers

struct Texts : introspective::Introspective<Texts> {
    MemDeclReadwrite(list, std::vector<double>) = {1, 2};
    MemDeclReadwrite(note, std::optional<std::string>);
    FnDecl(static twice, (std::string const& s) -> std::string) { return s + s; }
    FnDecl(static view, (std::string_view s) -> std::string_view) { return s.substr(1); }
    FnDecl(static length, (std::string_view s) -> std::size_t) { return s.size(); }
    FnDecl(static c_text, (char const* s) -> char const*) { return *s ? s : nullptr; }
    FnDecl(static greet, (std::string const& name, std::optional<int> times) -> std::string)
    {
        return name + std::to_string(times.value_or(-1));
    }
    FnDecl(static maybe, (bool b) -> std::optional<int>) { return b ? std::optional(5) : std::nullopt; }
    FnDecl(static both, (std::optional<int> a, std::optional<bool> b) -> int) { return a.value_or(7) + (b ? 100 : 0); }
    FnDecl(static sum, (std::vector<int> const& list) -> long)
    {
        long result = 0;
        for (int const one : list)
            result += one;
        return result;
    }
    FnDecl(static turned, (std::vector<std::vector<std::string>> list) -> std::vector<std::vector<std::string>>)
    {
        for (auto& inner : list)
            std::swap(inner.front(), inner.back());
        return list;
    }
    FnDecl(static bits, (std::vector<bool> list) -> std::vector<bool>)
    {
        list.flip();
        return list;
    }
    FnDecl(static holes, (std::vector<std::optional<int>> const& list) -> std::size_t) { return list.size(); }
    FnDecl(static invert, (std::map<std::string, int> const& map) -> std::map<std::string, int>)
    {
        std::map<std::string, int> result;
        for (auto const& [key, value] : map)
            result[key + "!"] = -value;
        return result;
    }
    FnDecl(static hashed, (std::unordered_map<std::string, std::vector<int>> const& map) -> std::size_t)
    {
        return map.at("a").size();
    }
};

TEST(Lua, TextsKeepAllBytes)
{
    State state;
    lua::Register<Texts, Texts()>(state);
    EXPECT_EQ(state.run("print(Texts.twice('ab'), Texts.view('abc'), Texts.c_text('x'), Texts.c_text(''))"),
              "abab bc x nil");
    EXPECT_EQ(state.run("print(#Texts.twice('a\\0b'), Texts.length('a\\0b\\0'), Texts.view('a\\0') == '\\0')"),
              "6 4 true");
    EXPECT_EQ(state.run("Texts.c_text('a\\0b')"), "error: c_text: argument 1: string without zero bytes expected");
    EXPECT_EQ(state.run("Texts.twice(5)"), "error: twice: argument 1: string expected, got number");
    EXPECT_EQ(state.run("Texts.c_text(nil)"), "error: c_text: argument 1: string expected, got nil");
}

TEST(Lua, OptionalValues)
{
    State state;
    lua::Register<Texts, Texts()>(state);
    EXPECT_EQ(state.run("print(Texts.greet('a'), Texts.greet('b', nil), Texts.greet('c', 3))"), "a-1 b-1 c3");
    EXPECT_EQ(state.run("Texts.greet('a', 'b')"), "error: greet: argument 2: number or nil expected, got string");
    EXPECT_EQ(state.run("Texts.greet()"), "error: greet: 1 to 2 arguments expected, got 0");
    EXPECT_EQ(state.run("Texts.greet('a', 1, 2)"), "error: greet: 1 to 2 arguments expected, got 3");
    EXPECT_EQ(state.run("print(Texts.maybe(true), Texts.maybe(false))"), "5 nil");
    EXPECT_EQ(state.run("print(Texts.both(), Texts.both(1), Texts.both(nil, false))"), "7 1 107");
    EXPECT_EQ(state.run("t = Texts.new() print(t.note) t.note = 'x' print(t.note) t.note = nil print(t.note)"),
              "nil\nx\nnil");
}

TEST(Lua, ListsAndTables)
{
    State state;
    lua::Register<Texts, Texts()>(state);
    EXPECT_EQ(state.run("print(Texts.sum({}), Texts.sum({1, 2, 3}))"), "0 6");
    EXPECT_EQ(state.run("Texts.sum({1, 'a'})"), "error: sum: argument 1: element 2: number expected, got string");
    EXPECT_EQ(state.run("Texts.sum({1, 2.5})"), "error: sum: argument 1: element 2: whole number expected, got 2.5");
    EXPECT_EQ(state.run("Texts.sum({1, 2, x = 3})"),
              "error: sum: argument 1: list of number expected, but the table has other keys");
    EXPECT_EQ(state.run("Texts.sum(1)"), "error: sum: argument 1: list of number expected, got number");
    EXPECT_EQ(state.run("local t = Texts.turned({{'a', 'b'}, {'c'}}) print(t[1][1], t[1][2], t[2][1], #t)"), "b a c 2");
    EXPECT_EQ(state.run("Texts.turned({{'a'}, {'b', 5}})"),
              "error: turned: argument 1: element 2: element 2: string expected, got number");
    EXPECT_EQ(state.run("local t = Texts.bits({true, false}) print(t[1], t[2])"), "false true");
    EXPECT_EQ(state.run("print(Texts.holes({1, nil, 3}))"), "3");
    EXPECT_EQ(state.run("local t = Texts.invert({a = 1, ['b c'] = 2}) print(t['a!'], t['b c!'], t.a)"), "-1 -2 nil");
    EXPECT_EQ(state.run("Texts.invert({a = {}})"), "error: invert: argument 1: key 'a': number expected, got table");
    EXPECT_EQ(state.run("Texts.invert({5})"),
              "error: invert: argument 1: table of number expected, but the table has other keys");
    EXPECT_EQ(state.run("print(Texts.hashed({a = {1, 2}}))"), "2");
    EXPECT_EQ(state.run("Texts.hashed({a = {1, {}}})"),
              "error: hashed: argument 1: key 'a': element 2: number expected, got table");
    EXPECT_EQ(state.run("t = Texts.new() t.list = {4, 5, 6} print(#t.list, t.list[3])"), "3 6.0");
    EXPECT_EQ(state.run("Texts.invert({[('long'):rep(20)] = {}})"),
              "error: invert: argument 1: key 'longlonglonglonglonglonglonglonglonglong...': number expected, got table");
    // A table with metamethods is read as it is, no function of the script runs.
    EXPECT_EQ(state.run("print(Texts.sum(setmetatable({1}, {__index = error, __len = error})))"), "1");
}

// ----- objects as arguments and results

struct Part : introspective::Introspective<Part> {
    MemDeclReadwrite(size, int) = 1;
    Part() = default;
    explicit Part(int s) : size(s) {}
    Counted counted;
};
struct Animal : introspective::Introspective<Animal> {
    MemDeclReadwrite(name, std::string) = "animal";
    FnDecl(virtual sound, () const -> std::string) { return "..."; }
    Animal() = default;
    virtual ~Animal() = default;
    Counted counted;
};
struct Weight : introspective::Introspective<Weight> {
    MemDeclReadwrite(kilograms, double) = 5;
    FnDecl(heavier, (Weight const& other) const -> bool) { return kilograms > other.kilograms; }
};
struct Dog : introspective::Introspective<Dog, Animal, Weight> {
    FnDecl(sound, () const -> std::string) override { return "woof"; }
    FnDecl(twin, () const -> Dog) { return *this; }
    explicit Dog(std::string n) { name = std::move(n); }
};

struct Workshop : introspective::Introspective<Workshop> {
    MemDeclReadwrite(part, Part);
    MemDeclReadonly(fixed_part, Part);
    MemDeclReadonly(owned, std::unique_ptr<Part>) = std::make_unique<Part>(8);
    MemDeclReadwrite(shared, std::shared_ptr<Part>);
    FnDecl(part_reference, () -> Part&) { return part; }
    FnDecl(constant_part, () const -> Part const&) { return part; }
    FnDecl(part_pointer, (bool b) -> Part*) { return b ? &part : nullptr; }
    FnDecl(static grow, (Part & p) -> void) { ++p.size; }
    FnDecl(static size_of, (Part const& p) -> int) { return p.size; }
    FnDecl(static size_of_copy, (Part p) -> int) { return p.size++; }
    FnDecl(static size_or_zero, (Part const* p) -> int) { return p ? p->size : 0; }
    FnDecl(static swallow, (std::unique_ptr<Part> p) -> int) { return p ? p->size : 0; }
    FnDecl(static swallow_two, (std::unique_ptr<Part> p, std::unique_ptr<Part> q) -> int) { return p->size + q->size; }
    FnDecl(static swallow_beside, (Part const& p, std::unique_ptr<Part> q) -> int) { return p.size + q->size; }
    FnDecl(static swallow_all, (std::vector<std::unique_ptr<Part>> list) -> int) { return int(list.size()); }
    FnDecl(static create, (int size) -> std::unique_ptr<Part>)
    {
        return size > 0 ? std::make_unique<Part>(size) : nullptr;
    }
    FnDecl(static share, (int size) -> std::shared_ptr<Part>) { return std::make_shared<Part>(size); }
    FnDecl(static share_constant, (int size) -> std::shared_ptr<Part const>) { return std::make_shared<Part>(size); }
    FnDecl(static larger, (Part & a, Part& b) -> Part&) { return a.size > b.size ? a : b; }
    FnDecl(static speak, (Animal const& a) -> std::string) { return a.name + " says " + a.sound(); }
    FnDecl(static adopt, (std::unique_ptr<Animal> a) -> std::string) { return "adopted " + a->name; }
    FnDecl(static weigh, (Weight const* w) -> double) { return w ? w->kilograms : 0; }
    FnDecl(static take_weight, (std::unique_ptr<Weight> w) -> double) { return w->kilograms; }
    FnDecl(static share_weight, (std::shared_ptr<Weight> w) -> long) { return w.use_count(); }
    FnDecl(static swallow_whole, (std::unique_ptr<Workshop> w) -> int) { return w->part.size; }
    FnDecl(static swallow_whole_beside, (Part const& p, std::unique_ptr<Workshop> w) -> int)
    {
        w.reset();  // `p` may not be a part of `w`
        return p.size;
    }
    FnDecl(static swallow_beside_list, (std::vector<Part const*> const& list, std::unique_ptr<Part> q) -> int)
    {
        return list.at(0)->size + q->size;
    }
    FnDecl(static swallow_before_list, (std::unique_ptr<Part> q, std::vector<Part> const& list) -> int)
    {
        return list.at(0).size + q->size;
    }
    FnDecl(static share_and_swallow, (std::vector<std::shared_ptr<Part>> const& list, std::unique_ptr<Part> q) -> int)
    {
        return list.at(0)->size + q->size;
    }
    FnDecl(static first_of, (std::vector<std::vector<Part*>> const& lists) -> Part&) { return *lists.at(0).at(0); }
    FnDecl(static same_list, (std::vector<Part*> list) -> std::vector<Part*>) { return list; }
    FnDecl(static list_of_owned, (int n) -> std::vector<std::unique_ptr<Part>>)
    {
        std::vector<std::unique_ptr<Part>> result;
        result.push_back(std::make_unique<Part>(n));
        return result;
    }
    FnDecl(static table_of_owned, (int n) -> std::map<std::string, std::unique_ptr<Part>>)
    {
        std::map<std::string, std::unique_ptr<Part>> result;
        result["a"] = std::make_unique<Part>(n);
        return result;
    }
    FnDecl(static text_of, (Part const& p, std::string const& text) -> std::string)
    {
        if (p.size < 0)
            throw std::runtime_error("negative: " + text);
        return text + std::string(100, 'x') + std::to_string(p.size);
    }
    FnDecl(static numbers, (std::map<std::string, int> const& table) -> int) { return int(table.size()); }
    FnDecl(static names, (std::vector<Animal const*> const& list) -> std::string)
    {
        std::string result;
        for (Animal const* const animal : list)
            result += animal->name;
        return result;
    }
    FnDecl(static parts, (int n) -> std::vector<Part>) { return std::vector<Part>(std::size_t(n), Part(n)); }
};

struct WithWorkshop : WithThermostat {
    WithWorkshop()
    {
        lua::Register<Part, Part(), Part(int)>(*this);
        lua::Register<Animal, Animal()>(*this);
        lua::Register<Weight, Weight()>(*this);
        lua::Register<Dog, Dog(std::string)>(*this);
        lua::Register<Workshop, Workshop()>(*this);
        run("w = Workshop.new() W = Workshop p = Part.new(3) dog = Dog.new('Rex')");
    }
};

TEST(LuaObjects, ArgumentsByReferenceValueAndPointer)
{
    WithWorkshop state;
    EXPECT_EQ(state.run("W.grow(p) print(p.size, W.size_of(p), W.size_of_copy(p), p.size)"), "4 4 4 4");
    EXPECT_EQ(state.run("print(W.size_or_zero(p), W.size_or_zero(nil))"), "4 0");
    EXPECT_EQ(state.run("W.grow(dog)"), "error: grow: argument 1: Part expected, got Dog");
    EXPECT_EQ(state.run("W.grow(nil)"), "error: grow: argument 1: Part expected, got nil");
    EXPECT_EQ(state.run("W.grow({size = 1})"), "error: grow: argument 1: Part expected, got table");
    EXPECT_EQ(state.run("W.grow(io.stdout)"), "error: grow: argument 1: Part expected, got userdata");
    EXPECT_EQ(state.run("W.size_or_zero(1)"), "error: size_or_zero: argument 1: Part or nil expected, got number");
    EXPECT_EQ(state.run("p.grow(p)"), "error: Part.grow: there is no such member");
    EXPECT_EQ(state.run("Workshop.part_reference(p)"), "error: part_reference: Workshop expected, got Part");
}

TEST(LuaObjects, BaseAndDerivedClasses)
{
    WithWorkshop state;
    EXPECT_EQ(state.run("print(dog.name, dog:sound(), W.speak(dog), W.speak(Animal.new()))"),
              "Rex woof Rex says woof animal says ...");
    EXPECT_EQ(state.run("dog.kilograms = 30 print(W.weigh(dog), dog:heavier(Weight.new()), Weight.new():heavier(dog))"),
              "30.0 true false");
    EXPECT_EQ(state.run("print(Weight.heavier(dog, dog))"), "false");  // the function of a base takes the derived object
    EXPECT_EQ(state.run("Dog.twin(Animal.new())"), "error: twin: Dog expected, got Animal");
    EXPECT_EQ(state.run("W.weigh(Animal.new())"), "error: weigh: argument 1: Weight or nil expected, got Animal");
    EXPECT_EQ(state.run("print(W.names({dog, Animal.new()}))"), "Rexanimal");
    EXPECT_EQ(state.run("W.names({dog, p})"),
              "error: names: argument 1: element 2: Animal or nil expected, got Part");
    EXPECT_EQ(state.run("local t = dog:twin() t.name = 'Max' print(t.name, dog.name, t == dog)"), "Max Rex false");
}

TEST(LuaObjects, ReferencesToParts)
{
    WithWorkshop state;
    EXPECT_EQ(state.run("w.part.size = 5 print(w.part.size, w:part_reference().size)"), "5 5");
    EXPECT_EQ(state.run("w.part = p p.size = 9 print(w.part.size)"), "3");
    EXPECT_EQ(state.run("w.fixed_part.size = 2"), "error: size: this Part is constant and cannot be changed");
    EXPECT_EQ(state.run("w:constant_part().size = 2"), "error: size: this Part is constant and cannot be changed");
    EXPECT_EQ(state.run("W.grow(w:constant_part())"),
              "error: grow: argument 1: this Part is constant and cannot be changed");
    EXPECT_EQ(state.run("print(w:constant_part().size, W.size_of(w:constant_part()))"), "3 3");
    EXPECT_EQ(state.run("print(w:part_pointer(false), w:part_pointer(true).size)"), "nil 3");
    EXPECT_EQ(state.run("print(w:part_reference() == w:part_reference(), w.part == p)"), "true false");
    EXPECT_EQ(state.run("print(w.owned.size, w.shared) w.shared = p print(w.shared == p, w.shared.size)"),
              "8 nil\ntrue 9");
    EXPECT_EQ(state.run("t = Thermostat.new() print(t:warm() == t, rawequal(t:warm(), t), t:warm().target)"),
              "true true 23.0");
}

TEST(LuaObjects, PartsKeepTheWholeAlive)
{
    WithWorkshop state;
    int const before = alive;
    state.run("part = Workshop.new().part again = part constant = Workshop.new():constant_part() collectgarbage()");
    EXPECT_EQ(state.run("part.size = 77 collectgarbage() print(part.size, again.size, constant.size)"), "77 77 1");
    EXPECT_GT(alive, before);
    state.run("part, again, constant = nil collectgarbage() collectgarbage()");
    EXPECT_EQ(alive, before);
    // A reference depends on all arguments of the function that returned it.
    state.run("a, b = Part.new(1), Part.new(2) l = W.larger(a, b) a, b = nil collectgarbage() collectgarbage()");
    EXPECT_EQ(state.run("print(l.size)"), "2");
    // References that come from references do not grow into a chain.
    EXPECT_EQ(state.run("w2 = Workshop.new() r = w2.part w2 = nil "
                        "for i = 1, 1000 do r = W.larger(r, r) end "
                        "for i = 1, 1000 do r = W.larger(r, Workshop.new():part_reference()) end "
                        "collectgarbage() print(r.size)"),
              "1");
}

TEST(LuaObjects, OwnersChange)
{
    WithWorkshop state;
    EXPECT_EQ(state.run("print(W.swallow(p), W.swallow(nil))"), "3 0");
    EXPECT_EQ(state.run("print(p.size)"),
              "error: size: this Part does not belong to the script any more, it was given away");
    EXPECT_EQ(state.run("W.swallow(p)"),
              "error: swallow: argument 1: this Part does not belong to the script any more, it was given away");
    EXPECT_EQ(state.run("print(tostring(p))"), "Part: given away");
    EXPECT_EQ(state.run("W.swallow(w.part)"), "error: swallow: argument 1: a Part that belongs to the script is "
                                              "expected, this one belongs to C++");
    // An object cannot be given away and used in the same call: the function could destroy what it works with.
    std::string const twice = "error: an object cannot be given away and used in the same call";
    EXPECT_EQ(state.run("q = Part.new(2) W.swallow_two(q, q)"), twice);
    EXPECT_EQ(state.run("W.swallow_beside(q, q)"), twice);
    EXPECT_EQ(state.run("print(q.size, W.swallow_beside(Part.new(1), q))"), "2 3");
    EXPECT_EQ(state.run("print(W.swallow_all{Part.new(1), Part.new(2)})"), "2");
    EXPECT_EQ(state.run("local q = Part.new(2) W.swallow_all{q, q}"), "error: the same object was given away twice");
    EXPECT_EQ(state.run("print(W.create(4).size, W.create(0), W.swallow(W.create(6)))"), "4 nil 6");
    EXPECT_EQ(state.run("print(W.adopt(dog))"), "adopted Rex");  // the destructor of Animal is virtual
    EXPECT_EQ(state.run("W.take_weight(Dog.new('x'))"), "error: take_weight: argument 1: this Dog cannot be given away as "
                                                        "an object of its base class, which has no virtual destructor");
    EXPECT_EQ(state.run("print(W.take_weight(Weight.new()))"), "5.0");
}

TEST(LuaObjects, ReferencesIntoObjectsThatWereGivenAway)
{
    WithWorkshop state;
    // The function destroys the workshop, so nothing may be left of its part.
    EXPECT_EQ(state.run("part = w.part print(W.swallow_whole(w))"), "1");
    EXPECT_EQ(state.run("print(part.size)"),
              "error: size: this Part depends on an object that was given away");
    EXPECT_EQ(state.run("W.grow(part)"),
              "error: grow: argument 1: this Part depends on an object that was given away");
    // The result can depend on each of several objects.
    EXPECT_EQ(state.run("w = Workshop.new() r = W.first_of({{w.part, Part.new(3)}}) print(r.size) W.swallow_whole(w)"),
              "1");
    EXPECT_EQ(state.run("print(r.size)"), "error: size: this Part depends on an object that was given away");
    state.run("w = Workshop.new()");
    std::string const twice = "error: an object cannot be given away and used in the same call";
    EXPECT_EQ(state.run("W.swallow_whole_beside(w.part, w)"), twice);
    EXPECT_EQ(state.run("print(w.part.size, W.swallow_whole_beside(Part.new(6), w))"), "1 6");
}

TEST(LuaObjects, ObjectsInTablesAreNotGivenAwayAndUsed)
{
    int const before = alive;
    {
        WithWorkshop state;
        std::string const twice = "error: an object cannot be given away and used in the same call";
        EXPECT_EQ(state.run("print(W.swallow_beside_list({p}, Part.new(4)))"), "7");
        EXPECT_EQ(state.run("W.swallow_beside_list({p}, p)"), twice);
        EXPECT_EQ(state.run("W.swallow_before_list(p, {p})"), twice);
        EXPECT_EQ(state.run("p = Part.new(3) W.share_and_swallow({p}, p)"), twice);
        EXPECT_EQ(state.run("print(p.size, W.share_and_swallow({p}, Part.new(4)))"), "3 7");
    }
    EXPECT_EQ(alive, before);
}

TEST(LuaObjects, ContainersOfObjects)
{
    int const before = alive;
    {
        WithWorkshop state;
        EXPECT_EQ(state.run("list = W.list_of_owned(5) tab = W.table_of_owned(6) collectgarbage() "
                            "print(list[1].size, tab.a.size, W.swallow(tab.a))"),
                  "5 6 6");
        // The result is a part of what the table contains, and the table is garbage.
        EXPECT_EQ(state.run("r = W.first_of({{Part.new(7), Part.new(8)}, {}}) collectgarbage() collectgarbage() "
                            "print(r.size)"),
                  "7");
        EXPECT_EQ(state.run("r = W.same_list({Workshop.new().part, Part.new(9)}) collectgarbage() collectgarbage() "
                            "print(r[1].size, r[2].size)"),
                  "1 9");
    }
    EXPECT_EQ(alive, before);
}

TEST(LuaObjects, SharedObjects)
{
    int const before = alive;
    {
        WithWorkshop state;
        auto shared = std::make_shared<Part>(40);
        lua::SetGlobal(state, "s", shared);
        EXPECT_EQ(shared.use_count(), 2);
        EXPECT_EQ(state.run("w.shared = s s.size = 41 print(w.shared.size, W.size_of(s)) collectgarbage()"), "41 41");
        EXPECT_EQ(shared.use_count(), 3);
        EXPECT_EQ(state.run("print(W.swallow(s))"), "error: swallow: argument 1: a Part that belongs to the script is "
                                                    "expected, this one belongs to C++");
        EXPECT_EQ(state.run("own = Part.new(6) w.shared = own own.size = 7 own = nil collectgarbage() "
                            "print(w.shared.size)"),
                  "7");
        EXPECT_EQ(shared.use_count(), 2);
        EXPECT_EQ(state.run("print(W.share(5).size)"), "5");
        EXPECT_EQ(state.run("W.share_constant(5).size = 1"), "error: size: this Part is constant and cannot be changed");
        EXPECT_EQ(state.run("print(W.share_weight(Dog.new('x')))"), "2");  // the script and the parameter
        state.close();
        EXPECT_EQ(shared.use_count(), 1);
    }
    EXPECT_EQ(alive, before);
}

TEST(LuaObjects, ObjectsOfCpp)
{
    WithWorkshop state;
    Thermostat kitchen(18);
    lua::SetGlobal(state, "kitchen", std::ref(kitchen));
    lua::SetGlobal(state, "constant", std::cref(kitchen));
    lua::SetGlobal(state, "copy", kitchen);
    EXPECT_EQ(state.run("kitchen:step(2) copy.target = 1 print(constant.target)"), "20.0");
    EXPECT_EQ(kitchen.target, 20);
    EXPECT_EQ(state.run("constant:step(1)"), "error: step: this Thermostat is constant and cannot be changed");
    EXPECT_EQ(state.run("print(constant.heating)"), "true");
    EXPECT_EQ(lua::Read<double>(state, -1), std::nullopt);
    lua::Push(state, "text");
    lua::Push(state, 5);
    lua::Push(state, std::vector<std::string>{"a"});
    EXPECT_EQ(lua::Read<std::string>(state, -3), "text");
    EXPECT_EQ(lua::Read<int>(state, -2), 5);
    EXPECT_EQ(lua::Read<std::vector<std::string>>(state, -1)->at(0), "a");
    EXPECT_EQ(lua::Read<bool>(state, -1), std::nullopt);
    lua_getglobal(state, "kitchen");
    EXPECT_EQ(lua::Read<Thermostat*>(state, -1).value(), &kitchen);
}

// ----- life time

TEST(LuaLifeTime, ManyObjects)
{
    int const before = alive;
    WithThermostat state;
    EXPECT_EQ(state.run("local sum = 0 for i = 1, 100000 do sum = sum + Thermostat.new(i):step(1) end print(sum)"),
              "5000150000.0");
    state.run("collectgarbage() collectgarbage()");
    EXPECT_EQ(alive, before);
    state.run("list = {} for i = 1, 1000 do list[i] = Thermostat.new() end");
    EXPECT_EQ(alive, before + 1000);
    state.close();
    EXPECT_EQ(alive, before);
}

TEST(LuaLifeTime, ObjectsAreUsedWhileTheStateIsClosed)
{
    int const before = alive;
    {
        WithThermostat state;
        // When the state is closed, the object is destroyed before this finalizer runs.
        state.run("holder = setmetatable({}, {__gc = function(h) result = pcall(function() return h.t.target end) end}) "
                  "holder.t = Thermostat.new()");
    }
    EXPECT_EQ(alive, before);
}

// Lua calls the finalizers of a script while it reserves memory, so other functions run in the middle of a call.
TEST(LuaLifeTime, FinalizersCallFunctionsDuringACall)
{
    int const before = alive;
    {
        WithWorkshop state;
        state.run("collectgarbage('incremental', 1, 1000, 1) other = Workshop.new() fired = 0 "
                  "function arm() setmetatable({}, {__gc = function() "
                  "  fired = fired + 1 other:part_reference() pcall(W.numbers, {}, 5) pcall(W.swallow_beside, 1, 2) end}) end");
        EXPECT_EQ(state.run("local parts = {} for i = 1, 3000 do for j = 1, 3 do arm() end "
                            "  parts[i % 20 + 1] = Workshop.new():part_reference() end "
                            "collectgarbage() local sum = 0 for _, part in ipairs(parts) do sum = sum + part.size end "
                            "print(sum, fired > 1000)"),
                  "20 true");
        EXPECT_EQ(state.run("local tab, texts = {x = 1, ['the key'] = 'text'}, {} "
                            "tab.x = nil for i = 1, 3000 do for j = 1, 3 do arm() end "
                            "  texts[select(2, pcall(W.numbers, tab))] = true end "
                            "for text in pairs(texts) do print(text) end"),
                  "numbers: argument 1: key 'the key': number expected, got string");
    }
    EXPECT_EQ(alive, before);
}

// Lua has less and less memory, until nothing works. Each time every C++ object has to be destroyed.
long requests_until_failure = -1;
void* limited_memory(void*, void* block, std::size_t, std::size_t size)
{
    if (size == 0) {
        std::free(block);
        return nullptr;
    }
    if (requests_until_failure > 0)
        --requests_until_failure;
    return requests_until_failure == 0 ? nullptr : std::realloc(block, size);
}

TEST(LuaLifeTime, NothingIsLostWithoutMemory)
{
    for (char const* const script :
         {"return Part.new(5).size", "return Workshop.new().part.size", "return W.text_of(Part.new(1), ('t'):rep(200))",
          "return W.text_of(Part.new(-1), ('t'):rep(200))", "return W.list_of_owned(1)[1].size",
          "return W.table_of_owned(1).a.size", "return W.share(1).size", "return W.parts(3)[3].size",
          "return W.first_of({{Part.new(7)}}).size", "return W.swallow(Part.new(1))", "return W.numbers({a = 'b'})"}) {
        int const before = alive;
        int failures = 0;
        for (int requests = 0; requests < 1000; ++requests) {
            requests_until_failure = -1;
            State state(lua_newstate(&limited_memory, nullptr));
            lua::Register<Part, Part(), Part(int)>(state);
            lua::Register<Workshop, Workshop()>(state, "W");
            state.run("Workshop = W");
            ASSERT_EQ(luaL_loadstring(state, script), LUA_OK);
            requests_until_failure = requests;
            bool const is_error = lua_pcall(state, 0, 0, 0) != LUA_OK;
            bool const has_failed = requests_until_failure == 0;
            requests_until_failure = -1;
            if (!has_failed)
                break;  // enough memory
            ASSERT_TRUE(is_error);
            EXPECT_STREQ(lua_tostring(state, -1), "not enough memory");
            ++failures;
            state.close();
            ASSERT_EQ(alive, before) << script << ", " << requests << " requests";
        }
        EXPECT_GT(failures, 2) << script;
        EXPECT_LT(failures, 1000) << script;
    }
}

// ----- exceptions

struct Failing : introspective::Introspective<Failing> {
    FnDecl(static fail, (std::string const& text, std::vector<std::string> const&) -> std::string)
    {
        throw std::runtime_error("failed: " + text);
    }
    FnDecl(static odd, () -> void) { throw 5; }
    explicit Failing(int) { throw std::invalid_argument("no object"); }
    Counted counted;
};

TEST(LuaErrors, ExceptionsBecomeErrors)
{
    int const before = alive;
    State state;
    lua::Register<Failing, Failing(int)>(state);
    EXPECT_EQ(state.run("Failing.fail(('long text '):rep(10), {'a', ('b'):rep(100)})"),
              "error: failed: long text long text long text long text long text long text long text long text long text "
              "long text ");
    EXPECT_EQ(state.run("Failing.odd()"), "error: a C++ function failed with an unknown exception");
    EXPECT_EQ(state.run("Failing.new(1)"), "error: no object");
    EXPECT_EQ(state.run("print(pcall(Failing.odd))"), "false a C++ function failed with an unknown exception");
    EXPECT_EQ(state.run("for i = 1, 1000 do pcall(Failing.fail, 'x', {'y'}) end print('done')"), "done");
    EXPECT_EQ(alive, before);
}

TEST(LuaErrors, ClassesThatAreNotRegistered)
{
    State state;
    lua::Register<Workshop, Workshop()>(state);
    EXPECT_EQ(state.run("print(Workshop.new().part)"), "error: the class Part is not registered in Lua");
    EXPECT_EQ(state.run("Workshop.create(1)"), "error: the class Part is not registered in Lua");
    EXPECT_THROW(lua::Push(state, Part()), std::logic_error);
    EXPECT_THROW(lua::Push(state, std::make_unique<Part>()), std::logic_error);
    int const top = lua_gettop(state);
    EXPECT_THROW(lua::Push(state, std::vector<Part>(3)), std::logic_error);
    EXPECT_THROW(lua::Push(state, std::vector<std::uint64_t>{1, ~std::uint64_t(0)}), std::range_error);
    EXPECT_EQ(lua_gettop(state), top);
}

// ----- overloads

struct Overloads : introspective::Introspective<Overloads> {
    FnDecl(static twice, (int a) -> int) { return 2 * a; }
    FnDecl(static twice, (std::string const& a) -> std::string) { return a + a; }
    FnDecl(static twice, (Part const& a, bool) -> int) { return a.size; }
    FnDecl(mixed, () -> std::string) { return "object"; }
    FnDecl(static mixed, (int) -> std::string) { return "class"; }
    FnDecl(change, (int) -> int) { return 1; }
    FnDecl(change, () -> int) { return 0; }
};

TEST(LuaErrors, Overloads)
{
    WithWorkshop state;
    lua::Register<Overloads, Overloads()>(state, "O");
    EXPECT_EQ(state.run("print(O.twice(21), O.twice('21'), O.twice(p, true))"), "42 2121 3");
    EXPECT_EQ(state.run("O.twice(true)"), "error: twice: no form of the function fits (boolean); possible: "
                                          "twice(number), twice(string), twice(Part, boolean)");
    EXPECT_EQ(state.run("O.twice(2.5)"), "error: twice: no form of the function fits (number); possible: "
                                         "twice(number), twice(string), twice(Part, boolean)");
    EXPECT_EQ(state.run("print(O.new():mixed(), O.mixed(1))"), "object class");

    // If the object itself is wrong, the message is about the object and not about the arguments.
    EXPECT_EQ(state.run("O.new().change(p, 1)"), "error: change: Overloads expected, got Part");
    EXPECT_EQ(state.run("O.new().change(1)"), "error: change: the object is missing, write object:change(...)");
    lua::SetGlobal(state, "constant", std::shared_ptr<Overloads const>(std::make_shared<Overloads>()));
    EXPECT_EQ(state.run("constant:change(1)"), "error: change: no form of the function fits (number); possible: "
                                               "change(number), change(); this Overloads is constant and cannot be changed");
    // A long list of arguments does not give a long message.
    EXPECT_EQ(state.run("O.twice(table.unpack({}, 1, 100000))"),
              "error: twice: no form of the function fits (nil, nil, nil, nil, nil, nil, nil, nil, ...); possible: "
              "twice(number), twice(string), twice(Part, boolean)");
    EXPECT_EQ(state.run("O.twice(1, 2, 3, 4, 5, 6, 7, 8)"),
              "error: twice: no form of the function fits (number, number, number, number, number, number, number, "
              "number); possible: twice(number), twice(string), twice(Part, boolean)");
}

// ----- several interpreters and threads

TEST(LuaStates, HaveNothingInCommon)
{
    WithThermostat first, second;
    first.run("t = Thermostat.new(1)");
    second.run("t = Thermostat.new(2)");
    EXPECT_EQ(first.run("print(t.target)"), "1.0");
    first.close();
    EXPECT_EQ(second.run("print(t.target)"), "2.0");
    State third;  // here the class is unknown
    EXPECT_THROW(lua::Push(third, Thermostat()), std::logic_error);
}

struct Counter : introspective::Introspective<Counter> {
    MemDeclReadwrite(value, long) = 0;
    FnDecl(add, (int a) -> void) { value += a; }
};

TEST(LuaStates, OneForEachThread)
{
    std::vector<std::thread> threads;
    std::vector<std::string> results(4);
    for (std::size_t i = 0; i < results.size(); ++i)
        threads.emplace_back([&results, i] {
            State state;
            lua::Register<Counter, Counter()>(state);
            results[i] = state.run("c = Counter.new() for i = 1, 2000 do c:add(i) pcall(c.add, c, 'x') end "
                                   "print(c.value, select(2, pcall(c.add, c, 'x')))");
        });
    for (std::thread& thread : threads)
        thread.join();
    for (std::string const& result : results)
        EXPECT_EQ(result, "2001000 add: argument 1: number expected, got string");
}

TEST(LuaStates, Coroutines)
{
    WithThermostat state;
    EXPECT_EQ(state.run("local c = coroutine.wrap(function(t) while true do coroutine.yield(t:step(1)) end end) "
                        "local t = Thermostat.new() c(t) print(c(t)) print(coroutine.wrap(t.step)(t, 1))"),
              "22.0\n23.0");
}

// ----- own types, described classes, private members, single functions

struct Point {
    double x, y;
    double length() const { return x * x + y * y; }
    void internal(int&) {}
};
struct Duration {
    long seconds;
};
struct Clock : introspective::Introspective<Clock> {
    MemDeclReadwrite(alarm, Duration) = {60};
    FnDecl(static add, (Duration a, std::vector<Duration> const& more) -> Duration)
    {
        for (Duration const& one : more)
            a.seconds += one.seconds;
        return a;
    }
    INTROSPECTIVE_NOTE(introspective::As<"end">, introspective::Doc<"the last second">);
    FnDecl(end_, () const -> long) { return 86399; }
    INTROSPECTIVE_NOTE(introspective::NotOffered);
    FnDecl(internal, (int&) -> void) {}

private:
    MemDeclReadwrite(secret, int) = 1;
    INTROSPECTIVE_NOTE(introspective::Offered);
    MemDeclReadwrite(offered, int) = 2;
};

int multiply(int a, int b) { return a * b; }
std::string multiply_text(std::string const& a, int b)
{
    std::string result;
    for (int i = 0; i < b; ++i)
        result += a;
    return result;
}

}  // namespace

INTROSPECT(Point, x, y, length, (internal, introspective::NotOffered));

// A duration is written as a text like "5m".
template <>
struct introspective::lua::Type<Duration> {
    static constexpr Text Name = "duration";
    static bool Check(lua_State* L, int index)
    {
        return lua_type(L, index) == LUA_TSTRING && Type<std::string_view>::Read(L, index).ends_with("m");
    }
    static Duration Read(lua_State* L, int index) { return {60 * std::stol(Type<std::string>::Read(L, index))}; }
    static void Push(lua_State* L, Duration const& value) { lua_pushfstring(L, "%dm", int(value.seconds / 60)); }
};

namespace {

TEST(LuaTypes, OwnTypes)
{
    State state;
    lua::Register<Clock, Clock()>(state);
    EXPECT_EQ(state.run("c = Clock.new() print(c.alarm) c.alarm = '7m' print(c.alarm)"), "1m\n7m");
    EXPECT_EQ(state.run("print(Clock.add('1m', {'2m', '3m'}))"), "6m");
    EXPECT_EQ(state.run("c.alarm = 5"), "error: alarm: duration expected, got number");
    EXPECT_EQ(state.run("Clock.add('1m', {'2m', '3'})"),
              "error: add: argument 2: element 2: duration expected, got string");
}

TEST(LuaTypes, NotesAndPrivateMembers)
{
    State state;
    lua::Register<Clock, Clock()>(state);
    EXPECT_EQ(state.run("c = Clock.new() print(c['end'](c), c.offered)"), "86399 2");
    EXPECT_EQ(state.run("print(c.secret)"), "error: Clock.secret: there is no such member");
    EXPECT_EQ(state.run("c.internal()"), "error: Clock.internal: there is no such member");
    EXPECT_EQ(state.run("c.end_()"), "error: Clock.end_: there is no such member");
}

TEST(LuaTypes, DescribedClasses)
{
    State state;
    lua::Register<Point, Point(double, double), Point()>(state);
    EXPECT_EQ(state.run("p = Point.new(3, 4) p.y = 5 print(p.x, p.y, p:length(), Point.new().x)"), "3.0 5.0 34.0 0.0");
}

TEST(LuaTypes, SingleFunctions)
{
    State state;
    lua_register(state, "multiply", (lua::Wrap<&multiply, &multiply_text>()));
    EXPECT_EQ(state.run("print(multiply(6, 7), multiply('ab', 3))"), "42 ababab");
    EXPECT_EQ(state.run("multiply({}, 1)"), "error: multiply: no form of the function fits (table, number); possible: "
                                            "multiply(number, number), multiply_text(string, number)");
    lua_register(state, "one", lua::Wrap<&multiply>());
    EXPECT_EQ(state.run("one(1, 'x')"), "error: multiply: argument 2: number expected, got string");
}

TEST(LuaTypes, ClassTablesWithoutGlobals)
{
    State state;
    int const top = lua_gettop(state);
    lua::PushClass<Thermostat, Thermostat()>(state);
    EXPECT_EQ(lua_gettop(state), top + 1);
    lua_setglobal(state, "T");
    EXPECT_EQ(state.run("print(T.new().target, Thermostat)"), "20.0 nil");
    lua::PushClass<Thermostat>(state);  // again, without constructors
    lua_setglobal(state, "T");
    EXPECT_EQ(state.run("T.new()"), "error: Thermostat.new: there is no such member");
}

}  // namespace
