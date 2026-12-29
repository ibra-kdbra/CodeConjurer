# introspective

C++20 has no reflection: a program cannot ask a class which members it has. With this header it can. You declare
functions and data in a slightly different form, and the compiler knows the list: names, types, addresses, order.

<!-- part of examples/first.cpp -->
```cpp
// The members of a class, listed by the compiler.
#include <introspective.h>

#include <iostream>

struct Thermostat : introspective::Introspective<Thermostat> {
    MemDeclReadwrite(target, double) = 20;
    MemDeclReadonly(current, double) = 18;
    FnDecl(step, (double by) -> double) { return target += by; }
    FnDecl(heating, () const -> bool) { return current < target; }
};

static_assert(introspective::count<Thermostat> == 4);
static_assert(introspective::has_member<Thermostat, "step">);

int main()
{
    Thermostat kitchen;
    introspective::for_each<Thermostat>([&](auto member) {
        std::cout << member.Name;
        if constexpr (member.Kind == introspective::MemberKind::Data)
            std::cout << " = " << member.get(kitchen) << '\n';
        else
            std::cout << ": function with " << member.Arity << " parameter(s)\n";
    });
}
```

<!-- run -->
```console
$ g++ -std=c++20 -Iinclude examples/first.cpp -o first && ./first
target = 20
current = 18
step: function with 1 parameter(s)
heating: function with 0 parameter(s)
```

What it is good for:

- **Script languages.** All members of a class can be used from Lua after one line. A binding for another language needs
  five functions, see [Your own binding](#your-own-binding); there is one for Python 3 in the examples.
- **Everything that needs all members:** showing, saving, comparing. The examples contain a text console for any object
  and a reader and writer for JSON.

An object does not become bigger, the class gets no virtual functions, nothing is registered and no code runs before
`main`: all lists are constants of the compiler.

## Installation

The library consists of the header `include/introspective.h`; `include/introspective_lua.h` is only needed for Lua. It is
enough to copy them. With CMake:

<!-- not run: the test "install" does the same -->
```console
$ cmake -S . -B build && cmake --build build
$ ctest --test-dir build --output-on-failure
$ cmake --install build --prefix /usr/local
```

<!-- part of tests/consumer/CMakeLists.txt -->
```cmake
    find_package(introspective 1.0 REQUIRED)
```

<!-- part of tests/consumer/CMakeLists.txt -->
```cmake
target_link_libraries(consumer PRIVATE introspective::introspective)
```

`add_subdirectory` works as well, with the same name of the target. The target switches on C++20. It does not link Lua;
do that with `find_package(Lua 5.4)`, as `examples/CMakeLists.txt` shows.

Packages of Debian and Ubuntu: `g++` or `clang`, `cmake`, `libgtest-dev` for the tests; optional are `liblua5.4-dev`
(Lua), `python3-dev` (Python), `catch2` and `doctest-dev` (tests that the headers get along with each other). What is
missing is left out, and its tests appear as skipped.

The options `INTROSPECTIVE_BUILD_EXAMPLES`, `INTROSPECTIVE_BUILD_TESTS` and `INTROSPECTIVE_INSTALL` are on if the project
is built by itself and off with `add_subdirectory`.

## Declaring members

A class derives from `introspective::Introspective<Self>`, or `introspective::Introspective<Self, Base1, Base2>` if it
has base classes. Its members are written with macros:

| Form | Meaning | For a script |
|---|---|---|
| `MemDecl(name, type)` | variable | **no access** |
| `MemDeclReadonly(name, type)` | variable | can be read |
| `MemDeclWriteonly(name, type)` | variable | can be written |
| `MemDeclReadwrite(name, type)` | variable | can be read and written |
| `FnDecl(name, (parameters) -> result)` | function | can be called |
| `FnDecl(name, template(...), (parameters) -> result)` | function template | no access |
| `FnDeclGetter(name, () const -> result)` | function without parameters | looks like a variable that can be read |
| `FnDeclSetter(name, (type value) -> void)` | function with one parameter | looks like a variable that can be written |

`MemDecl` alone gives a script nothing; one of the other three is needed. C++ code uses all members as usual.

<!-- part of tests/readme_test.cpp -->
```cpp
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
```

- Specifiers stand in front of the name: `static`, `constexpr`, `inline`, `virtual`, also several.
- What belongs to the function stands behind its parameters: `const`, `volatile`, `&`, `&&`, `noexcept`. A function that
  does not change the object is `() const -> int`; `() -> int const` is something else, a constant result.
- `override`, `final`, `= 0`, `= default` and the body follow behind the closing parenthesis.
- Packs of template parameters are written `typenames Ts` and `autos ns`. Default arguments are possible:
  `template(typename T = char, auto n = 3)`.
- Members can stand on one line, far from each other, between `#if` and `#endif` or inside your own macros. The order is
  that of the text.

### Private members

Members in a `private` or `protected` part are recorded, too. The usual questions leave them out;
`introspective::All` asks for all of them: `count<Account, introspective::All>`,
`Account::GetMembers<introspective::All>()`. A script cannot see them, except if the class wants it.

### Notes

`INTROSPECTIVE_NOTE(...)` in front of a member adds something to it:

| Note | Meaning |
|---|---|
| `introspective::Doc<"text">` | a description, `member.Help` |
| `introspective::As<"name">` | another name for scripts, `member.ScriptName` |
| `introspective::Offered` | a script may use this private member |
| `introspective::NotOffered` | a script may not use this public member |
| `introspective::Virtual` | the function is virtual, though the word is missing (see [Limits](#limits)) |

`Readonly`, `Getter` and `Setter` do in the list of the next section what the macros of this name do in a class.

### Classes that cannot be changed

`INTROSPECT` lists the members of a class from outside, for example of a class from another library or of a structure from
C. It stands behind the class, in any namespace or in a function. A wrong name is an error in this line. All questions and
bindings work as for other classes.

<!-- part of examples/foreign.cpp -->
```cpp
namespace geometry {  // from another library

struct Shape {
    std::string name = "shape";
};
struct Rectangle : Shape {
    double width = 2, height = 3;
    void resize(double factor) { width *= factor, height *= factor; }
    void resize(double w, double h) { width = w, height = h; }
    double area() const { return width * height; }
};

}  // namespace geometry

INTROSPECT(geometry::Shape, name);
INTROSPECT((geometry::Rectangle, geometry::Shape),                        // the class and its base class
           (width, introspective::Doc<"in metres">),                      // with a remark
           height,
           (resize, void(double)),                                        // one of several functions
           (resize, void(double, double), introspective::As<"set_size">), // this one has another name for scripts
           (area, introspective::Getter));                                // looks like a variable for scripts

class Account : public introspective::Introspective<Account> {
    MemDeclReadwrite(pin, int) = 1234;  // private: a script cannot see it

    INTROSPECTIVE_NOTE(introspective::Offered, introspective::Doc<"in cents">);
    MemDeclReadonly(balance, long) = 500;  // private, but a script can read it

public:
    INTROSPECTIVE_NOTE(introspective::NotOffered);
    FnDecl(audit, () const -> bool) { return balance >= 0; }  // public, but nothing for scripts
};
```

The rest of `examples/foreign.cpp` prints these members:

<!-- run -->
```console
$ g++ -std=c++20 -Iinclude examples/foreign.cpp -o foreign && ./foreign
geometry::Rectangle
    width, in metres
    height
    resize
    set_size
    area
    name
Account
    pin, not for scripts, private
    balance, private, in cents
    audit, not for scripts
Account has 1 public member(s) and 3 in total
area 24
```

### Base classes

The members of the listed base classes belong to the class; own members come first, then those of the bases in the order
of the list. Bases that are not reflective may be listed and add nothing. Base classes get their arguments through
`Introspective`; with several of them, there is one `Construct(...)` for each. A class can also derive from its bases
directly and name them with `INTROSPECTIVE_CLASS`:

<!-- part of tests/readme_test.cpp -->
```cpp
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
```

A base that exists once because of `virtual` inheritance is counted once, a base that is there twice is counted twice.

## Asking for members

All answers are constants, so they work in `static_assert` and `if constexpr`.

| Question | In the class | Answer |
|---|---|---|
| `count<T>` | `T::GetReflectiveMemberCount()` | number of members |
| `members<T>()` | `T::GetMembers()` | the list; `Len` is its length |
| `member_at<T, 0>()` | `T::GetMemberByIndex<0>()` | one member |
| `member_named<T, "step">()` | `T::GetMemberByName<"step">()` | the first member with this name |
| `member_named<T, "step", double(double)>()` | `T::GetMemberByName<"step", double(double)>()` | the function with this type |
| `members_named<T, "step">()` | | a list of all members with this name |
| `has_member<T, "step">` | | is there one? |
| `for_each<T>(function)` | | calls `function(member)` for each member |
| `TypeName<T>()`, `ShortTypeName<T>()` | | name of the class with and without namespaces |
| `ClassAndBases<T>` | | `TypeList` of the class and all reflective bases |

A member that does not exist is an error of the compiler, with the name and the class in the text.

A member has these constants: `Name`, `ScriptName`, `Help`, `Kind` (`Function`, `Data`, `Template`), `Access`, `Arity`,
`IsStatic`, `IsConst`, `IsVirtual`, `IsNoexcept`, `IsVariadic`, and for scripts `IsOffered`, `IsReadable` and
`IsWritable`. Its types are `Type` (of the variable or function), `Pointer`, `Result`, `Parameters`, `Class` and
`DeclaringClass`. The texts can be used as `std::string_view` and as `char const*`, and joined with a `std::string` by `+`.
As with `std::string_view`, a string is made by `std::string(member.Name)`; `printf` needs `member.Name.c_str()`.

A member also has functions:

- `Stencilled()` is the pointer that C++ knows: `&T::name`. For a template the arguments are given:
  `Stencilled<int, 3>()`.
- `get(object)` and `set(object, value)` read and write a variable, `call(object, arguments...)` calls a function. For
  static members the object is left out.

<!-- part of tests/readme_test.cpp -->
```cpp
constexpr auto x = introspective::member_named<Point, "x">();
static_assert(x.Name == "x" && x.Kind == introspective::MemberKind::Data && !x.IsStatic);
static_assert(std::is_same_v<decltype(x)::Type, int>);
static_assert(x.Stencilled() == &Point::x);
```

<!-- part of tests/readme_test.cpp -->
```cpp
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
```

## Lua

`introspective_lua.h` is a complete binding for Lua 5.4. `Register` makes a class known, with the constructors that a
script may use:

<!-- part of examples/lua.cpp -->
```cpp
    Thermostat kitchen;  // declared before the state, so it lives longer than all scripts
    std::unique_ptr<lua_State, void (*)(lua_State*)> const state(luaL_newstate(), &lua_close);
    lua_State* const L = state.get();
    luaL_openlibs(L);

    introspective::lua::Register<Sensor, Sensor(std::string)>(L);
    introspective::lua::Register<Thermostat, Thermostat(), Thermostat(double)>(L);
    introspective::lua::SetGlobal(L, "kitchen", std::ref(kitchen));
```

<!-- part of examples/thermostat.lua -->
```lua
local t = Thermostat.new(21)
print(t:step(2.5), t:step())
print(Thermostat.clamp(30, 5, 25))
t.target = 17
print(t.target, t.heating)

-- The object `kitchen` belongs to the C++ program.
kitchen.target = 22

-- The sensor goes to the thermostat for good; what comes back is a reference to it.
local window = t:add(Sensor.new("window"))
window.offset = -0.25
print(window.name, window.offset, #t:names())

-- Mistakes are errors of Lua.
for _, mistake in ipairs {
    function() t:step("warm") end,
    function() t.step(1) end,
    function() Thermostat.clamp(1, 2) end,
    function() t.current = 1 end,
    function() print(t.colour) end,
    function() t:add(nil) end,
} do
    print(select(2, pcall(mistake)))
end
```

<!-- run with Lua -->
```console
$ build/examples/lua_example examples/thermostat.lua
23.5	24.0
25.0
17.0	false
window	-0.25	1
examples/thermostat.lua:17: step: no form of the function fits (string); possible: step(number), step()
examples/thermostat.lua:18: step: the object is missing, write object:step(...)
examples/thermostat.lua:19: clamp: 3 arguments expected, got 2
examples/thermostat.lua:20: Thermostat.current: read only
examples/thermostat.lua:21: Thermostat.colour: there is no such member
examples/thermostat.lua:22: a sensor is needed
C++: the target of the kitchen is 22
```

Of several functions with one name the first one is called that fits the arguments. Every argument is checked; a mistake
is an error of Lua that names the function, the position and what was expected.

| C++ | Lua |
|---|---|
| numbers, `char`, enumerations | number; it has to be whole and in the range of a whole type |
| `bool` | boolean, nothing else |
| `std::string`, `std::string_view` | string, also with zero bytes |
| `char const*` | string without zero bytes; as a result also `nil` |
| `std::optional<T>` | `T` or `nil`; at the end of the arguments it can be left out |
| `std::vector<T>` | table with the elements 1 to n; it is copied |
| `std::map<std::string, T>` | table with strings as keys; it is copied |
| reflective class: `T`, `T&`, `T const&` | an object of the class or of a derived class |
| `T*` | the same, or `nil` |
| `std::unique_ptr<T>` | an object that belongs to the script goes to C++, the script cannot use it any more; or `nil` |
| `std::shared_ptr<T>` | the object belongs to both; or `nil` |

Strings are not converted to numbers. For another type write a specialisation of `Type`; without it the compiler says
that this type is unknown.

<!-- part of tests/readme_lua_test.cpp -->
```cpp
template <>
struct introspective::lua::Type<Colour> {
    static constexpr introspective::Text Name = "colour";  // for the error messages
    static bool Check(lua_State* L, int index)
    {
        if (lua_type(L, index) != LUA_TSTRING)
            return false;
        std::string_view const text = lua_tostring(L, index);
        return text == "red" || text == "green";
    }
    static Colour Read(lua_State* L, int index)
    {
        return lua_tostring(L, index) == std::string_view("red") ? Colour::Red : Colour::Green;
    }
    static void Push(lua_State* L, Colour value) { lua_pushstring(L, value == Colour::Red ? "red" : "green"); }
};
```

Further functions: `SetGlobal(L, "name", value)` and `Push(L, value)` give a value to Lua, `Read<T>(L, index)` reads one
as `std::optional<T>`, `PushClass<T, Constructors...>(L)` leaves the table of the class on the stack instead of storing
it under a name, and `Wrap<&function, &another...>()` makes a `lua_CFunction` of functions that belong to no class:

<!-- part of tests/readme_lua_test.cpp -->
```cpp
    constexpr auto number_or_text = introspective::lua::Wrap<static_cast<int (*)(int)>(&twice),
                                                             static_cast<std::string (*)(std::string const&)>(&twice)>();
    lua_register(L, "twice", number_or_text);
```

### How long objects live

- Objects that a script creates belong to Lua and are destroyed by its garbage collector.
- `SetGlobal` and `Push` copy or move the value. With `std::ref(object)` the script uses the object of the program. It
  has to live longer than the state, so declare it before the state. With `std::shared_ptr` there is nothing to observe:

<!-- part of tests/readme_lua_test.cpp -->
```cpp
    auto const lamp = std::make_shared<Lamp>();
    introspective::lua::SetGlobal(L, "lamp", lamp);  // the script and the program share it
```

- A function that returns a reference or a pointer gives the script exactly that. The object and the arguments of the
  call, also those in tables, are kept alive as long as the script has the result. If the function destroys what an
  earlier result refers to (an element of a `std::vector` that grows, the old object of a `std::unique_ptr` that gets a
  new one), the script must not use this result any more; nothing can check that.
- A result by value and a new object do not keep the arguments alive. If a constructor stores a reference to an argument,
  use `std::shared_ptr` for it. A `std::string_view` or `char const*` as a parameter is good until the function returns.
- An object that was given to C++ as a `std::unique_ptr` cannot be used by the script any more, and neither can earlier
  results that depend on it. It cannot be given away and used in the same call either: `s:eat(s)` and `eat(s.part, s)`
  are errors. An object of a derived class can only be given away as its base class if this has a virtual destructor.
- Every state is independent. Each thread can have its own; one state must not be used by two threads at once.

### Exceptions

An exception must not pass through Lua, which is written in C. The binding catches every exception of your functions; it
becomes an error of Lua with the text of `what()`. All C++ objects of the call are destroyed before the error is raised,
because Lua may leave the function with `longjmp`; this is also true if Lua itself has no memory left for the result.
`introspective_lua.h` needs exceptions switched on, `introspective.h` does not.

### Scripts that you do not trust

A script reaches only the members of the registered classes, and it cannot pass off an object of one class as one of
another. With the library `debug` of Lua it could, because this library can exchange metatables. So do not open it for
such scripts.

## Your own binding

A script language calls C++ through functions of one type, `Sig`; for Lua this is `int (*)(lua_State*)`.
`MarshalledFns<Sig>(T::GetMembers())` is a `std::array` with one element for each function that a script can call:

| Field | `step` with one parameter | reading `target` | writing `target` | |
|---|---|---|---|---|
| `Name` | `step` | `target` | `target=` | |
| `ArityString` | `(_)` | *(empty)* | `(_)` | one `_` for each parameter, the object does not count |
| `ErasedSig` | `step(_)` | `target` | `target=(_)` | both together; different for functions with different numbers of parameters |
| `IsStatic` | `false` | `false` | `false` | needs no object |
| `Fn` | | | | the function of type `Sig` |

The order is that of the members; the functions for writing stand behind all others. Those of variables
return the new value.

How values travel is described once for the language in a specialisation of `introspective::ArgsMarshalling<Sig>`. Here
`ctx...` are the parameters of `Sig`, and `Ret` is its result:

| Function | Task |
|---|---|
| `template <bool isStatic, typename... Args> bool PrepareExtraction(ctx...)` | do the arguments fit? |
| `template <bool isStatic, typename Arg> auto FromEmbedded(ctx..., std::size_t where)` | reads one argument |
| `template <typename R> Ret ToEmbedded(ctx..., R value)` | gives the result to the script |
| `Ret ToEmbedded(ctx...)` | the same for a function that returns `void` |
| `Ret FailExtracted(ctx...)` | the arguments did not fit |

**Positions.** For a member function the object is argument 0, with the type `T&` or `T const&`, and is the first of
`Args`; the first written parameter is argument 1. For a static function the first parameter is argument 0.

**Order.** First `PrepareExtraction` is asked. If it returns `false`, neither `FromEmbedded` nor your function runs, also
if `Ret` is `void`. Then each argument is read exactly once, from the first to the last on all compilers. Values are
moved, not copied; a result by reference, and so every variable, arrives in `ToEmbedded<T&>` or `ToEmbedded<T const&>` as a
reference. To find out its type, compare `std::remove_cvref_t<R>`.

This is a complete binding for a language that knows only numbers (the class `Thermostat` below it is like the one at the
top, with overloads and static members):

<!-- part of examples/binding.cpp -->
```cpp
struct Call {
    void* object;  // for functions that are not static
    std::vector<double> arguments;
    double result = 0;
};
using ScriptFn = int (*)(Call&);  // the type of function that the language calls: 1 result, 0 results, -1 refused

template <>
struct introspective::ArgsMarshalling<ScriptFn> {
    template <class Arg>
    static constexpr bool is_object = std::is_class_v<std::remove_cvref_t<Arg>>;

    template <bool isStatic, typename... Args>
    static bool PrepareExtraction(Call& call)
    {
        return call.arguments.size() == sizeof...(Args) - (isStatic ? 0 : 1);
    }
    template <bool isStatic, typename Arg>
    static decltype(auto) FromEmbedded(Call& call, std::size_t where)
    {
        if constexpr (is_object<Arg>)
            return static_cast<Arg>(*static_cast<std::remove_reference_t<Arg>*>(call.object));
        else
            return static_cast<std::remove_cvref_t<Arg>>(call.arguments[where - (isStatic ? 0 : 1)]);
    }
    template <typename R>
    static int ToEmbedded(Call& call, R value)
    {
        call.result = double(value);
        return 1;
    }
    static int ToEmbedded(Call&) { return 0; }
    static int FailExtracted(Call&) { return -1; }
};
```

<!-- run -->
```console
$ g++ -std=c++20 -Iinclude examples/binding.cpp -o binding && ./binding
target
current
units  static
step(_)
step()
clamp(_,_,_)  static
heating()
reset()
target=(_)
units=(_)  static
step(2.5) returned 1 result: 22.5
```

A real binding also has to check the class of an object before it uses its address. `introspective_lua.h` and
`examples/python_binding.h` show how, with `RuntimeClassOf<T>`: a constant for each class that finds the base classes of
an object while the program runs.

**Overloads.** Lua and Python find functions by their name alone. For them there is `DispatchedFns<Sig>(T::GetMembers())`,
with one element for each name: `Name`, `IsProperty`, `IsStatic`, `Fn`, and the texts of all forms in `Forms` and
`FormCount`. `Fn` asks `PrepareExtraction` for each function with this name in the order of declaration and calls the
first one that fits. A variable hides everything with its name in the base classes and is itself hidden by a function of
a derived class, so a script cannot write one variable and read another.

**What a script cannot call.** Templates, functions with `...` and functions with `&&` are left out.
`UncallableNames(T::GetMembers())` is an array of their names; compare its size with 0 in a `static_assert` if nothing may
be missing.

**Single functions.** `MarshallFn<Sig, &function>()` wraps a function that belongs to no class; with several functions it
is an overload like above. `MarshallConstructors<Sig, T, T(), T(double)>()` creates objects and returns them as
`std::unique_ptr<T>`.

**Exceptions.** Without `HandleException` an exception of your function leaves the wrapper and flies into the
interpreter. That is undefined behaviour if the interpreter is written in C, so a real binding needs this function.
These functions are optional:

| Function | Task |
|---|---|
| `Ret HandleException(ctx..., std::exception_ptr)` | gets every exception; none leaves the wrapper |
| `Ret FailExtracted(ctx..., introspective::Refusal const&)` | instead of the one above; has the name and the possible forms |
| `Ret Finish(ctx..., Ret result)` | the last step. All C++ objects of the call are destroyed, so it may leave with `longjmp` |
| `template <typename Arg> constexpr Text NameOfType()` | name of a type for the texts of the forms: `step(number)` |
| `template <typename Class> constexpr Text NameOfConstructor()` | name of a constructor for the same texts |

<!-- part of tests/readme_test.cpp -->
```cpp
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
```

## Further examples

**`inspector.h`** is a text console for any reflective object. It reads commands from the keyboard, a pipe or a file. The
exit status is 1 if a command from a pipe or file failed.

<!-- run -->
```console
$ build/examples/inspector examples/commands.txt
> list
target          number    read, write
current         number    read
room            text      read, write
floor           number    read, write
step            (number) -> number
step            () -> number
heating         () -> boolean
clamp           (number, number, number) -> number
reset           ()
> set target 25
> call step 2.5
27.5
> get heating
heating is a function, use: call heating
> call heating
true
> set target warm
target: number expected, got 'warm'
```

**`json.h`** writes the variables of an object as JSON and reads them back, with nested classes, `std::vector`, `std::map`
and `std::optional`. A wrong text gives an error with line and column and changes nothing.

<!-- run -->
```console
$ build/examples/json
{
  "room": "kitchen",
  "target": 20.5,
  "sensors": [
    {
      "name": "window",
      "offset": 0
    },
    {
      "name": "door",
      "offset": -0.25
    }
  ],
  "password": null
}
```

**`python_binding.h`** is a binding for Python 3. It supports numbers, `bool`, `std::string`, `std::vector`,
`std::optional` and reflective classes.

<!-- part of examples/thermostat.py -->
```python
from house import Sensor, Thermostat

t = Thermostat(21)
print(t.step(2.5), t.step(), Thermostat.clamp(30, 5, 25))
t.target = 17
print(t.target, t.heating, Thermostat.mean([1, 2, 6]), Thermostat.mean([]))
t.sensor.offset = -0.25
print(t.sensor.name, t.sensor.offset)
```

<!-- run with Python -->
```console
$ PYTHONPATH=build/examples python3 examples/thermostat.py
23.5 24.0 25.0
17.0 False 3.0 None
window -0.25
TypeError: step: no form fits these arguments, possible are step(float), step()
TypeError: clamp: 3 arguments expected, got 2
AttributeError: attribute 'current' of 'house.Thermostat' objects is not writable
AttributeError: 'house.Thermostat' object has no attribute 'colour'
ValueError: wrong code
TypeError: Sensor: argument 1: str expected, got int
```

## Names

The header defines the short macros of this page and otherwise only macros that begin with `INTROSPECTIVE_`. If one of the
short names is in your way, define `INTROSPECTIVE_NO_SHORT_NAMES` before the header and use the long ones:

| Short | Long |
|---|---|
| `FnDecl`, `FnDeclGetter`, `FnDeclSetter` | `INTROSPECTIVE_FN`, `INTROSPECTIVE_FN_GETTER`, `INTROSPECTIVE_FN_SETTER` |
| `MemDecl` | `INTROSPECTIVE_MEM` |
| `MemDeclReadonly`, `MemDeclWriteonly`, `MemDeclReadwrite` | `INTROSPECTIVE_MEM_READONLY`, `INTROSPECTIVE_MEM_WRITEONLY`, `INTROSPECTIVE_MEM_READWRITE` |
| `INTROSPECT` | `INTROSPECTIVE_DESCRIBE` |

Inside your class the macros declare only names that begin with `introspective_`, and the base class has the four
functions `Get...` of the table above.

## Limits

- **Compile time** grows with the number of members. CPU seconds for one file with n functions of one parameter and their
  wrappers from `MarshalledFns`, without optimisation, the smallest of three runs on an Intel Xeon with 2.1 GHz. The
  first line is the time for the headers alone:

  | n | GCC 13.3 | Clang 18.1 |
  |---|---|---|
  | 0 | 0.4 | 0.5 |
  | 10 | 0.5 | 0.6 |
  | 50 | 0.7 | 0.8 |
  | 100 | 1.1 | 1.1 |
  | 200 | 1.9 | 2.0 |
  | 250 | 2.3 | 2.5 |

  No option of the compiler is needed. The tests contain classes with up to 250 members; one with 1000 functions
  that is registered for Lua needs about half a minute. `INTROSPECT` takes up to 2048 entries. A list that is too long is an
  error, never a missing member. `IntrospectiveSettings<T>` is accepted and has no effect.
- **Compilers.** GCC 12 or newer and Clang 16 or newer are accepted; the tests ran with GCC 12, 13 and 14 and with Clang
  18, 19 and 20 on Linux, x86-64, and with Clang 18 also with libc++. Other compilers get an error.
- A class inside a function can use the macros, but C++ allows no templates as its members.
- `IsVirtual` comes from the word `virtual` and from the listed base classes. A function that overrides one of a base that
  is not listed needs the note `Virtual`, and so does every virtual function in `INTROSPECT`.
- If there are several functions with one name in a class, each needs its result written out: `-> auto` works only for a
  function that has the name for itself. If one of them is `= delete`, GCC does not find the others.
- `Access` of a protected member is `Private` if the class is `final`: there is no derived class that could tell the
  difference.
- `INTROSPECT` has to stand before the first question about the class; otherwise the answer is that it is not reflective.
- If a class derives from two reflective classes, but lists only one or none of them, the compiler reports that
  `introspective_slot` is ambiguous. List all of them.
- `auto` as the type of a variable or parameter and attributes such as `[[nodiscard]]` cannot stand inside of the macros.
- `Stencilled` takes types and values, but no templates, as arguments.
- References and bit-fields can be declared in the class and used with `get` and `set`, but `Stencilled` and `INTROSPECT`
  need a pointer to the member, which C++ does not have for them.
