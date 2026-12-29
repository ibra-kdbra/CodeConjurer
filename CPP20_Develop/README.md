# kit

Small building blocks for C++20 programs: arrays and views, optional and variant, generators, text, strong types, enumerations that know
their names, signals, sorted sets, and a binary format that can read data from strangers. kit consists of headers only and needs nothing but the
standard library. Each part can be used alone.

| Part (CMake target) | Headers | Content |
|---|---|---|
| `kit::arrays` | `slice.hpp`, `array.hpp`, `iterate.hpp` | views of elements, three arrays, `zip` and `enumerate` |
| `kit::sorted` | `sorted.hpp` | a set in one sorted block, a view with the same searches |
| `kit::generator` | `generator.hpp` | coroutines that yield values |
| `kit::text` | `text.hpp` | text views, text of fixed capacity, concatenation |
| `kit::strong` | `strong.hpp` | types of their own around a value |
| `kit::enums` | `enums.hpp` | enumerations with names |
| `kit::types` | `types.hpp` | lists of types and of numbers |
| `kit::tuple`, `kit::optional`, `kit::variant` | `tuple.hpp`, `optional.hpp`, `variant.hpp` | relatives of the standard types |
| `kit::record` | `record.hpp`, `bits.hpp` | objects with rarely used properties, a set of bits |
| `kit::signals` | `signal.hpp` | events and their receivers |
| `kit::serialize` | `serialize.hpp`, `serialize_std.hpp` | values as bytes, and back |
| `kit::compare`, `kit::hash`, `kit::stream`, `kit::format` | `compare.hpp`, `hash.hpp`, `stream.hpp`, `format.hpp` | comparison, `std::hash`, `<<`, `std::format` |
| `kit::fmt` | `fmt.hpp` | output with [{fmt}](https://fmt.dev) |

The target `kit::kit` contains all parts except `kit::fmt`, the only one that needs another library.

## Adding kit to a project

**As a subdirectory.** Copy the directory into the project. The names of targets and headers are the same as for an installed package, and the
tests stay switched off.

```cmake
cmake_minimum_required(VERSION 3.20)
project(example LANGUAGES CXX)
add_subdirectory(kit)
add_executable(example main.cpp)
target_link_libraries(example PRIVATE kit::text kit::enums)
```

**Installed.** `cmake --install build --prefix <directory>` copies the headers, a package file for CMake and one for pkg-config.

```cmake
cmake_minimum_required(VERSION 3.20)
project(example LANGUAGES CXX)
find_package(kit 1.0 REQUIRED COMPONENTS text enums)
add_executable(example main.cpp)
target_link_libraries(example PRIVATE kit::text kit::enums)
```

Without `COMPONENTS` all parts are found. A component that does not exist is an error that names it. If the directory is no standard one, CMake
needs `-DCMAKE_PREFIX_PATH=<directory>`. Without CMake, the include directory is enough: `g++ -std=c++20 $(pkg-config --cflags kit) main.cpp`,
where `PKG_CONFIG_PATH` contains `<directory>/share/pkgconfig`.

## Building and testing

The headers need no build. The tests need CMake 3.20 and GoogleTest; {fmt}, Python 3 and pkg-config are used if they are there. On
Ubuntu 24.04:

```sh
sudo apt install build-essential cmake libgtest-dev libfmt-dev python3 pkg-config
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

| Option | Meaning |
|---|---|
| `-DKIT_TESTS=OFF` | no tests; this is the default in a subdirectory |
| `-DKIT_INSTALL=OFF` | nothing is installed; this is the default in a subdirectory |
| `-DKIT_FUZZ=ON` | builds `fuzz/fuzz_reading` with libFuzzer, needs Clang |
| `-DCMAKE_CXX_STANDARD=23` | builds the tests as C++23 |

The fuzzer runs as long as it is told to: `build/fuzz/fuzz_reading -max_total_time=60`.

These compilers were tried on 2026-12-29 on Ubuntu 24.04 (x86-64): GCC 13.3 with C++20 and C++23, and Clang 18.1 with C++20 and the standard library
of GCC 13. CMake was tried in the versions 3.20, 3.28 and 4.0, {fmt} in the versions 9.1, 10.2 and 11.0. The headers use
some extensions that both compilers have (`__PRETTY_FUNCTION__`, `_Pragma("GCC ...")`), so Visual C++ is not supported.

## What holds for all parts

- **Contracts.** A wrong use, like a position outside of an array, ends the program with a message that names file, line and condition. Without
  `NDEBUG` these checks are active; `-DKIT_CHECKED=1` or `-DKIT_CHECKED=0` for the whole program overrides this. The function `at` of arrays, slices,
  texts and sets, `value` of an optional and `get` of a variant always check, and throw.
- **Exceptions.** Whatever an element throws reaches the caller, and nothing leaks. No move is `noexcept` if that of an element is not. The sections
  below say what an object contains after a failure.
- **Threads.** Nothing is shared behind the scenes. Different objects can be used in different threads, one object needs a lock like a type of the
  standard library.
- **Constant expressions.** Everything works at compile time, too, except for `sparse_record`, generators, signals, serialization and output.
- **Comparison, hash, output** are in separate headers: `optional<int>(1) == 1` needs `compare.hpp`, `std::hash` needs `hash.hpp`.
- `kit::signal` has the same name as the function `signal` of POSIX, so write `kit::signal` and no `using namespace kit`.

## Slices and arrays

`slice<T>` is an address and a count, `slice<const T>` only reads. `fixed_array` keeps its elements in the object, `heap_array` has a length that is
chosen once, `growing_array` can grow.

```cpp
#include <kit/array.hpp>
#include <kit/iterate.hpp>
#include <iostream>
#include <string>
#include <vector>

int sum(kit::slice<const int> numbers)
{
    int result = 0;
    for (int each : numbers)
        result += each;
    return result;
}

int main()
{
    kit::growing_array numbers(5, 1, 4);         // growing_array<int>
    numbers.append(numbers.all().first(2));      // its own elements are allowed
    numbers.insert(1, 9);
    numbers.remove(0, 1);
    const std::vector<int> standard{1, 2, 3};
    std::cout << sum(numbers) << ' ' << sum(standard) << ' ' << *kit::largest(numbers.all()) << '\n';

    std::vector<std::string> names{"Ada", "Bo"};
    const kit::heap_array<std::string> moved(kit::moving(names)); // moves the elements, not the container
    for (auto [position, name] : kit::enumerate(moved))
        std::cout << position << ' ' << name << '\n';
    for (auto [name, number] : kit::zip(moved, numbers))
        std::cout << name << number << ' ';
    std::cout << '\n';
}
```

```text
20 6 9
0 Ada
1 Bo
Ada9 Bo1 
```

- **Compared with `std::span` and `std::vector`:** a constant slice of changeable elements still changes them, as `std::span` does; both convert into each
  other. A `growing_array` takes parts of itself in every operation, never uses braces for elements, and can add elements whose content is not set
  (`append_open`). It has no iterators that survive a change, no allocator parameter, and `std::vector` is known to everybody: prefer it if none
  of these points matters. `heap_array` saves the capacity, `fixed_array` checks positions.
- **Largest and smallest.** `largest(values)` returns an optional reference, because an empty slice has no largest element.
- **`zip`** ends with the shorter sequence. `zip` and `enumerate` take every range, also generators; a temporary container lives as long as the loop.
- **Parts.** `first`, `last`, `middle` and so on want as many elements as they are asked for; `first_at_most` and its relatives give what is there.
- **Cost.** `push_back` takes constant time on average, the capacity grows by half. Inserting and removing move the elements behind.
- **Exceptions.** If an operation at the end of a `growing_array` throws, the array is as before. `insert`, `splice` and `remove` in the middle can leave
  other elements there if assigning or moving throws, but always complete ones. Sizes that are too large give `std::length_error`.

## Sorted sets

```cpp
#include <kit/sorted.hpp>
#include <iostream>
#include <string>
#include <string_view>

int main()
{
    const kit::sorted_set all = merged(kit::sorted_set(5, 1, 7), kit::sorted_set(3, 7, 9));
    for (int each : all)
        std::cout << each << ' ';
    std::cout << "\n5 is at " << *all.position_of(5) << ", 6 would be at " << all.lower_position(6) << '\n';

    kit::sorted_set<std::string> names;
    const auto [position, is_new] = names.insert("pear");
    names.insert("apple");
    std::cout << position << is_new << ' ' << names.contains(std::string_view("pear")) << ' ' << names[0] << '\n';

    static constexpr int primes[] = {2, 3, 5, 7, 11};
    static_assert(kit::sorted_view(primes).contains(7));
}
```

```text
1 3 5 7 9 
5 is at 2, 6 would be at 3
01 1 apple
```

- **Compared with `std::set`:** one block instead of a node for each value, positions, and any key that the order can compare. But inserting and
  removing take linear time: for a set that changes all the time `std::set` or `std::unordered_set` is faster. Values cannot be changed inside of the set.
- **Equal** are two values if neither comes before the other; the first one stays. The third example shows `sorted_view`, which searches in memory of
  others. That this memory is sorted is checked in debug builds.
- **Cost.** Searches need logarithmic time, building from n values n log n comparisons, merging linear time.
- **Exceptions.** The set is unchanged after a failure if its values can be copied or can be moved without exceptions; otherwise it can be empty.

## Generators

```cpp
#include <kit/generator.hpp>
#include <iostream>
#include <string>
#include <vector>

struct folder {
    std::string name;
    std::vector<folder> content;
};
kit::generator<const std::string&> names(const folder& top)
{
    co_yield top.name;
    for (const folder& each : top.content)
        co_yield kit::elements_of(names(each));
}

int main()
{
    const folder home{"home", {{"music", {{"rock", {}}, {"jazz", {}}}}, {"text", {}}}};
    for (const std::string& name : names(home))
        std::cout << name << ' ';

    auto by_hand = names(home);
    by_hand.advance();
    std::cout << "| " << by_hand.value() << ' ' << by_hand.has_value() << '\n';
}
```

```text
home music rock jazz text | home 1
```

- **The body** starts at the first `advance()`. A `generator<T>` gives values that the caller may move away, `generator<T&>` the objects themselves.
- **Compared with `std::generator`** of C++23: it works with C++20, can be used by hand, and can be moved into a variable and continued later. It has no
  allocator parameter. A loop in place can be faster, because each value resumes the coroutine by an indirect call.
- **Cost.** One allocation for each call of a coroutine. With `elements_of` a value costs the same at every depth, and a depth of 50000 needs no stack.
- **Exceptions** of the body reach the caller of `advance()` or of the loop; the generator is finished then. Advancing a finished one does nothing.
- **Limits.** Parameters that are references must live as long as the generator; that is a property of all coroutines.

## Text

```cpp
#include <kit/stream.hpp>
#include <kit/text.hpp>
#include <iomanip>
#include <iostream>
#include <vector>

template <kit::fixed_text Name> struct column {
    static constexpr kit::text_view name = Name; // text as a template argument
};
constexpr auto title = kit::exact_text([] { return kit::concat("table of ", 2 * 21, " rows"); });

int main()
{
    const std::vector<int> numbers{8, 15, 255};
    const std::string line = kit::concat(column<"id">::name, ": ", kit::join_all(", ", numbers)).str();
    std::cout << line << '\n' << title << ' ' << title.size() << '\n';
    std::cout << kit::concat(kit::number(255, 16), ' ', kit::number(7, 10, 3), ' ', kit::number('A')) << '\n';
    std::cout << '[' << std::setw(6) << kit::text_view(line).first(2) << "]\n";

    char buffer[8];
    std::cout << kit::concat("too long: ", 12345).write_to(buffer) << " characters needed\n";
}
```

```text
id: 8, 15, 255
table of 42 rows 16
ff 007 65
[    id]
15 characters needed
```

- **`text_view`** is a `std::string_view` that remembers whether a zero byte follows, so `c_str()` is possible for literals and strings. A `const char*` has to
  be wrapped by `text_view::from_c_string`. Use `std::string_view` in interfaces that others call.
- **`concat` and `join`** write nothing before the length is known: `str()` allocates once, `write_to(buffer)` never, and returns the needed length without
  writing if the buffer is too small. A `char` is a character, all other integers are numbers, and a `bool` is refused, because nobody knows which text is
  meant. Results refer to named texts and keep temporary ones.
- **Compared with `std::format`:** faster to compile and usable at compile time, but there are no options and no floating point numbers.
- **`fixed_text<Capacity>`** throws `std::length_error` if a text does not fit.

## Strong types

```cpp
#include <kit/format.hpp>
#include <kit/hash.hpp>
#include <kit/stream.hpp>
#include <kit/strong.hpp>
#include <iostream>
#include <unordered_set>

struct Meters : kit::strong<Meters, double, kit::printable, kit::hashable, kit::addable, kit::scalable> { using strong::strong; };
struct Seconds : kit::strong<Seconds, double, kit::printable> { using strong::strong; };

double speed(Meters way, Seconds time) { return way.value() / time.value(); }

int main()
{
    const Meters way = Meters(90) + 2 * Meters(5);
    std::cout << way << ' ' << speed(way, Seconds(8)) << ' ' << (way > Meters(99)) << '\n';
    // speed(Seconds(8), way), speed(100, 8) and way == Seconds(8) are compile errors.
    std::cout << std::unordered_set<Meters>{way, way}.size() << ' ' << std::format("{:.3f}", way) << '\n';
}
```

```text
Meters{100} 12.5 1
1 Meters{100.000}
```

- **Tags** switch abilities on: `printable`, `hashable`, `serializable`, `addable`, `scalable`. Any other type can be a tag as well, and
  `kit::has_tag<T, tag>` asks for it, so rules of a program can be attached. Equality and order always exist if the value has them.
- **A structure, no alias**, so it can be declared before it is defined, error messages show its name, and mixing two of them is an error.
- **Cost.** None at run time; the size is that of the value. For units of time use `std::chrono`, which also converts them.
- **Limits.** The line `using strong::strong;` is necessary. The macro-free form means that the name is written twice.

## Enumerations

```cpp
#include <kit/enums.hpp>
#include <cstdint>
#include <iostream>

namespace shop {
KIT_ENUM(Fruit, std::uint8_t, Apple = 1, Cherry, Pear = 2 * Cherry);
KIT_ENUM(Rights, int, Read = 1, Write = 2, Run = 4);
}
using shop::Fruit, shop::Rights;

int main()
{
    for (const auto& each : kit::enum_members<Fruit>())
        std::cout << each.position << ' ' << each.name << ' ' << int(each.value) << '\n';
    std::cout << Fruit::Pear << ", " << Fruit{9} << ", " << kit::full_enum_name<Fruit>() << '\n';
    std::cout << kit::describe_flags(Rights(5)) << ", " << kit::describe_flags(Rights(10)) << '\n';
    std::cout << (kit::enum_from_name_ignoring_case<Fruit>("cherry").value() == Fruit::Cherry) << kit::is_member<Fruit>(257) << '\n';
    static_assert(*kit::name_of(Fruit::Pear) == "Pear");
}
```

```text
0 Apple 1
1 Cherry 2
2 Pear 4
Pear (4), [unknown] (9), shop::Fruit
Read | Run, Write | 8
10
```

- **`KIT_ENUM(Name, Type, ...)`** declares a normal `enum class`. The enumerators are written as always, with any constant expression, digit separators,
  letters outside of ASCII, and a comma at the end. The compiler calculates the values; only the names are read from the text.
- **Compared with libraries that try all values in a range:** there is no range, so every 64 bit value works, but the enumeration has to be
  declared with the macro. For an enumeration of somebody else, a `switch` is the way.
- **Unknown values** have no name: `name_of` returns an empty optional. If several enumerators have the same value, the first one gives the name.
- **Cost.** Value to name takes logarithmic time, name to value linear time. The tables are constants.
- **Limits.** 1 to 1024 enumerators; not inside of a function; no attributes at enumerators; an earlier enumerator cannot be a template argument in the
  value of a later one (`B = twice<A>::value`). All of these are compile errors. Two enumerators whose names differ only in upper and lower case are found
  in the order of their declaration by `enum_from_name_ignoring_case`, after an exact match.

## Lists of types, and tuples

```cpp
#include <kit/compare.hpp>
#include <kit/stream.hpp>
#include <kit/tuple.hpp>
#include <kit/types.hpp>
#include <iostream>
#include <string>
#include <type_traits>
#include <variant>

using list = kit::type_list<int, const char&, void>;
static_assert(std::is_same_v<kit::type_at<1, list>, const char&>);
static_assert(kit::position_of<void>(list{}) == 2 && !kit::contains<char>(list{}));
static_assert(std::is_same_v<kit::transferred<kit::type_list<int, char>, std::variant>, std::variant<int, char>>);
using primes = kit::number_list<int, 2, 3, 5>;

int main()
{
    std::string name = "Ada";
    kit::tuple values(1, name, 'y');                       // tuple<int, std::string, char>
    kit::tuple<std::string&, int> reference(name, 2);
    kit::get<0>(reference) += "!";
    std::cout << values << ' ' << reference << ' ' << (values < kit::tuple(1, name, 'a')) << '\n';

    auto& [number, text, letter] = values;
    number = 7;
    kit::for_each_with_position(values, [](auto position, const auto& each) { std::cout << position << '=' << each << ' '; });
    for (int each : kit::number_values<primes>())
        std::cout << each;
    std::cout << '\n';
}
```

```text
[1; Ada; y] [Ada!; 2] 1
0=7 1=Ada 2=y 235
```

- **`type_at`** keeps `const`, references and arrays. A position outside of the list is one short compile error.
- **Compared with `std::tuple`:** `for_each`, output, trivial copies of trivial elements, and tuples of several hundred elements without a deep
  recursion of templates. It is no `std::tuple`: use the standard type where an interface wants one. A `tuple<int&&>` cannot be copied.
- **Cost.** The size is that of a structure with the same members in this order; empty elements need no memory of their own.
- **Exceptions.** As for `std::tuple`, a failed assignment can leave the first elements assigned.

## Optional and variant

```cpp
#include <kit/compare.hpp>
#include <kit/optional.hpp>
#include <kit/stream.hpp>
#include <kit/variant.hpp>
#include <iostream>
#include <string>

kit::optional<int> half(int number) { return number % 2 == 0 ? kit::optional(number / 2) : kit::none; }

int main()
{
    kit::optional<std::string> name = "Ada";
    std::cout << name.apply(&std::string::size) << ' ' << kit::optional(12).and_then(half).and_then(half) << ' ' << half(5) << '\n';
    *name.apply([](std::string& text) -> char& { return text[0]; }) = 'I'; // an optional reference to the first letter
    std::cout << name << ' ' << half(5).value_or(-1) << ' ' << name.holds_and([](const std::string& text) { return text.size() > 2; }) << '\n';

    kit::compact_optional<double> width;                                         // as large as a double
    kit::compact_optional<int, kit::value_is_empty<-1>> position = 3;
    std::cout << sizeof(width) << ' ' << width << ' ' << sizeof(position) << ' ' << position << '\n';

    kit::variant<int, std::string> value = "text";
    const auto show = [&] {
        return value.visit([](int number) { return "number " + std::to_string(number); }, [](const std::string& text) { return "text of " + std::to_string(text.size()); });
    };
    std::cout << show() << ", ";
    value = 5;
    std::cout << show() << ", " << value << '\n';
}
```

```text
3 3 none
Ida -1 1
8 none 4 3
text of 4, number 5, <5>
```

- **`optional<T&>`** refers to an object; assigning another object changes the reference. It cannot be made from a temporary object.
- **`apply`** gives an optional of the result. If the function returns a reference, the result is an optional reference; if it returns nothing, so does `apply`.
- **`compact_optional`** uses one value as "empty": any not-a-number for floating point types, or what `value_is_empty<V>` or an own rule says. **Storing
  this value makes it empty.** Choose it for large arrays of optionals, otherwise the normal form is safer.
- **`variant::visit`** takes one function for all alternatives or one for each. A missing one is a compile error that names the alternative.
  `kit::visit(function, a, b)` visits several at once.
- **Exceptions.** If replacing a value by `emplace` fails, the optional is empty and the variant has no value (`is_valueless()`); visiting it throws
  `wrong_alternative`. Assigning a copy keeps the old value if the copy fails and the type moves without exceptions.
- **Reasons for the standard types:** other libraries know them, and debuggers show them well.

## Records with rarely used properties

```cpp
#include <kit/record.hpp>
#include <kit/stream.hpp>
#include <iostream>
#include <string>

struct Title { std::string text; };
struct Border { int width; };
struct Image { double pixels[100]; };
using Properties = kit::sparse_record<Title, Border, Image>;

int main()
{
    Properties none;
    Properties some(Border{3}, Title{"door"});
    std::cout << sizeof(some) << ' ' << none.block_size() << ' ' << some.block_size() << '\n';
    std::cout << some.has<Image>() << some.has<Title>() << ' ' << some.get<Border>()->width << '\n';
    const Properties wide = some.with(Border{9}).without<Title>();
    std::cout << wide.size() << ' ' << wide.get<Border>()->width << '\n';
    std::cout << kit::sparse_record<int, char, double>('c', 1) << '\n';
}
```

```text
16 0 36
01 3
1 9
{1; c}
```

- **Purpose.** Many objects with many possible properties, of which each has only a few. The object holds one address and one bit for each type;
  the values lie together in one block of exactly the needed size, each with its alignment. Without values there is no block.
- **Compared with a structure of optionals:** much smaller if little is there. But every access looks for its place, and adding or removing a property makes a
  new block. If most properties exist, a structure is better.
- **Exceptions.** If making a new value fails, nothing changes. If moving the other values fails, nothing changes either if they can be copied.
- `kit::bit_set<Count>` is the set of bits inside. Unlike `std::bitset` it finds the next bit and needs one byte for up to 8 bits.

## Signals

```cpp
#include <kit/signal.hpp>
#include <iostream>
#include <string>

struct logger {
    std::string lines;
    void add(const std::string& text) { lines += text + ';'; }
};

int main()
{
    kit::signal<std::string> renamed;
    logger log;
    kit::subscriptions all;
    all += renamed.subscribe(log, &logger::add);
    kit::subscription once;
    once = renamed.subscribe([&](const std::string& text) {
        std::cout << "first name: " << text << '\n';
        once.reset(); // a receiver may end itself, or others, while it is called
    });
    renamed.emit("Ada");
    renamed.emit("Bo");
    std::cout << log.lines << ' ' << renamed.size() << '\n';
    all.clear();
    renamed.emit("nobody hears this");
    std::cout << log.lines << ' ' << renamed.size() << '\n';
}
```

```text
first name: Ada
Ada;Bo; 1
Ada;Bo; 0
```

- **Lifetime.** A receiver is called as long as its `subscription` lives. Signal and subscription can end in any order. If a signal is moved, the
  subscriptions follow it. For a member function the object must live as long as the subscription.
- **While a signal is emitted** everything is allowed: ending subscriptions, adding receivers, emitting again, moving or destroying the signal. A receiver that
  was removed is not called any more; a new one is called from the next emission on.
- **Arguments** reach all receivers as the same constant object, without a copy. A receiver that takes a value gets its own.
- **Exceptions** of a receiver end the emission and reach the caller. The signal stays usable.
- **Threads.** A signal together with its subscriptions needs a lock of the user if several threads use it.
- **Cost.** One allocation for each subscription and one virtual call for each receiver. For exactly one receiver, a `std::function` is enough.

## Values as bytes

An own type is described once, by the list of its members, and can then be measured, written and read.

```cpp
#include <kit/enums.hpp>
#include <kit/serialize_std.hpp>
#include <cstdio>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <vector>

KIT_ENUM(Level, std::uint16_t, Low = 1, High = 3);

struct Player {
    std::string name;
    Level level = Level::Low;
    std::map<std::string, std::vector<std::optional<std::int32_t>>> scores;
    static constexpr auto kit_members()
    {
        return kit::members(kit::member("name", &Player::name), kit::member("level", &Player::level), kit::member("scores", &Player::scores));
    }
};

int main()
{
    Player ada{"Ada", Level::High, {{"chess", {7, std::nullopt}}}};
    kit::heap_array<std::byte> bytes = kit::to_bytes(ada);
    for (std::byte each : bytes.all().first(9))
        std::printf("%02x ", static_cast<unsigned>(each));
    std::printf("... %zu bytes\n", bytes.size());

    const Player copy = kit::from_bytes<Player>(bytes); // throws kit::read_error if the data is wrong
    std::printf("%s %d\n", copy.name.c_str(), *copy.scores.at("chess")[0]);

    bytes[7] = std::byte{2}; // no level has this number
    const auto result = kit::try_from_bytes<Player>(bytes);
    if (!result)
        std::printf("%s at byte %zu, member %s\n", kit::describe(result.failure.kind), result.failure.position, result.failure.member.c_str());
}
```

```text
03 00 00 00 41 64 61 03 00 ... 32 bytes
Ada 7
these bytes are no value of the type at byte 7, member level
```

- **A type of somebody else** is described from outside: `template <> struct kit::described<T> { static constexpr auto members() { ... } };`. If reading
  needs more than filling the members, specialize `kit::codec<T>`; its comment in `serialize.hpp` shows the three functions.
- **Writing:** `to_bytes` allocates exactly the size that `byte_size` tells, `append_bytes` adds to a `growing_array`, `write_bytes` uses the memory
  of the caller and writes nothing if it is too small. The size is calculated first, so the value is walked through twice.
- **Reading:** `from_bytes` wants all bytes to be used; `byte_reader` reads several values one after the other.
- **Unknown enumerators** are an error for enumerations of `KIT_ENUM`, unless `format_options::unknown_enumerators` is set. Other enumerations take every number.
- **Types without a row in the table below**, such as `std::list`, need a `kit::codec`; without one the compiler says so.
- **Not in the format:** names, types and versions. Both sides have to know what is stored. If other programs or later versions have to understand the data,
  a format with a description of its own, like CBOR or Protocol Buffers, is the better choice.

### The format

| Type | Bytes |
|---|---|
| integers, `float`, `double` | all bytes of the number, the lowest one first |
| `bool` | one byte, 0 or 1 |
| enumerations, strong types, `std::chrono::duration` | like the number or value inside |
| text | the count in 4 bytes, then the characters |
| `std::vector`, `growing_array`, `heap_array`, `sorted_set`, `std::set`, `std::unordered_set` | the count in 4 bytes, then the elements |
| `std::vector<bool>` | the count in 4 bytes, then 8 values in each byte, the first one in the lowest bit |
| `std::map`, `std::unordered_map` | the count in 4 bytes, then each key with its value |
| `std::array`, `fixed_array`, tuples, `std::pair`, own types | the elements or members one after the other, without a count and without gaps |
| `optional`, `compact_optional`, `std::optional`, `std::unique_ptr` | one byte 0, or one byte 1 and the value |
| `kit::variant` | the position of the alternative in 1 byte (2 bytes above 256 alternatives), then its value |
| `std::variant` | the position of the alternative in 4 bytes, then its value |
| `bit_set`, `std::bitset` | 8 bits in each byte, the first one in the *highest* bit |
| `sparse_record` | a `bit_set` of the values that exist, then these values |
| `nothing`, `std::monostate` | no bytes |

For example, the text `ab` is `02 00 00 00 61 62`, and an `optional<std::uint16_t>` with 5 is `01 05 00`. The same value always gives the same bytes: unordered
containers are written in the order of the bytes of their entries. Bits that are not used are 0.

`format_options` as a template argument changes the format, for both directions: `order = std::endian::big` turns the bytes of all numbers and counts around (packed
bits stay), `count_bytes` can be 1, 2, 4 or 8. A count that does not fit throws `write_error` and is never cut. `long double` and `wchar_t`, whose size depends on the
machine, are compile errors unless `platform_types` is set.

### Data from strangers

Reading never touches memory outside of the data, whatever the bytes are. Every count is compared with the rest of the data before memory is
allocated. These are errors: missing or additional bytes, a count that is too large, an unknown alternative or enumerator, a `bool` other than 0 and 1,
equal keys, values of a `sorted_set` in a wrong order, and unused bits that are set. Each error has a kind, a position and, in own types, the name of
the member. The result is a new object, so after an error the old one is unchanged.

`read_limits` bounds what the data can demand:

| Member | Default | Meaning |
|---|---|---|
| `memory_factor`, `memory_extra` | 16, 16 MiB | all containers together may take 16 times the size of the data plus 16 MiB |
| `depth` | 500 | how many objects may lie in each other |
| `empty_elements` | 65536 | how many elements without bytes, like `nothing`, may be counted |

Honest data can reach the first limit, too: a million empty `std::optional<std::string>` need one byte each in the data and 40 in memory. Then the caller
has to allow more. The stack that 500 levels need depends on the types; with large own types a smaller depth is right for threads with a small stack.

## Output

`stream.hpp` writes the types of kit to narrow and wide streams, and respects width, fill and alignment for the whole text.

| Type | Example |
|---|---|
| tuple | `[1; y]` |
| optional, compact_optional | `5`, `none` |
| variant | `<4>`, without a value `<>` |
| `sparse_record` | `{5; c}` |
| `nothing` | `∅` |
| strong types with the tag `printable` | `Meters{2.5}`, or `Names{not printable}` if the value has no output |
| enumerations (without this header) | `Pear (3)`, `[unknown] (5)` |

`format.hpp` for `std::format` and `fmt.hpp` for {fmt} know texts, strong types and enumerations, also inside of ranges. The options of a strong type are those of
its value: `{:.2f}`.

## Differences from the standard types

| Type | Difference | Reason |
|---|---|---|
| `slice` | `first`, `last`, `without_first`, `without_last`, `middle`, each also with `_at_most` | the name says what happens if there are fewer elements |
| `growing_array` | `growing_array(5, 1)` has the elements 5 and 1 | the same rule for all arrays; `with_defaults(5)` makes five default elements |
| `optional` | comparing needs `compare.hpp` | only programs that compare compile it |
| `optional<T&>` | exists | results of searches |
| `variant` | an alternative takes a value of exactly its type before overload resolution is asked | `variant<int, long>` and a `long` are clear |
| `variant` | with 255 or more alternatives the index grows to 2 bytes | the size stays as small as possible |
| `tuple`, `optional`, `variant` | ordered if there is only `<` for an element, as `std::weak_ordering` | older types do not have `<=>` |
| `bit_set` | contracts instead of exceptions, no conversion to text | small, and usable in constant expressions |
| `signal`, `sorted_set`, `sparse_record` | no counterpart | |

## Compile times

`tools/compile_time.py` compiles generated files, each with one use of every element, and prints the smallest CPU time of three runs and the largest amount of
memory. The size is the number of types or enumerators. The counterpart of `KIT_ENUM` is a plain enumeration with a `switch` for the names that is written by hand. The
table is the output of

```sh
tools/compile_time.py --compiler g++ --compiler clang++
```

on 2026-12-29 with GCC 13.3 and Clang 18.1.

| Compiler | Part | Size | kit | Standard C++ |
|---|---|---|---|---|
| g++ | tuple | 10 | `kit::tuple` 0.06 s, 34 MiB | `std::tuple` 0.12 s, 46 MiB |
| g++ | tuple | 100 | `kit::tuple` 0.25 s, 60 MiB | `std::tuple` 0.59 s, 129 MiB |
| g++ | tuple | 500 | `kit::tuple` 3.57 s, 254 MiB | `std::tuple` 26.22 s, 1900 MiB |
| g++ | variant | 10 | `kit::variant` 0.36 s, 88 MiB | `std::variant` 0.12 s, 44 MiB |
| g++ | variant | 100 | `kit::variant` 1.11 s, 162 MiB | `std::variant` 1.28 s, 169 MiB |
| g++ | variant | 500 | `kit::variant` 15.43 s, 574 MiB | `std::variant` 204.57 s, 2544 MiB |
| g++ | type at a position | 10 | `kit::type_at` 0.04 s, 29 MiB | `std::tuple_element_t` 0.08 s, 39 MiB |
| g++ | type at a position | 100 | `kit::type_at` 0.06 s, 33 MiB | `std::tuple_element_t` 0.15 s, 58 MiB |
| g++ | type at a position | 500 | `kit::type_at` 0.63 s, 77 MiB | `std::tuple_element_t` 5.39 s, 1533 MiB |
| g++ | enumeration | 10 | `KIT_ENUM` 0.41 s, 101 MiB | `enum class and switch` 0.12 s, 46 MiB |
| g++ | enumeration | 100 | `KIT_ENUM` 0.45 s, 113 MiB | `enum class and switch` 0.12 s, 48 MiB |
| g++ | enumeration | 500 | `KIT_ENUM` 0.62 s, 158 MiB | `enum class and switch` 0.16 s, 55 MiB |
| clang++ | tuple | 10 | `kit::tuple` 0.07 s, 92 MiB | `std::tuple` 0.14 s, 100 MiB |
| clang++ | tuple | 100 | `kit::tuple` 0.24 s, 109 MiB | `std::tuple` 0.73 s, 177 MiB |
| clang++ | tuple | 500 | `kit::tuple` 2.39 s, 493 MiB | `std::tuple` 27.57 s, 5051 MiB |
| clang++ | variant | 10 | `kit::variant` 0.48 s, 121 MiB | `std::variant` 0.13 s, 100 MiB |
| clang++ | variant | 100 | `kit::variant` 1.09 s, 161 MiB | `std::variant` 1.19 s, 187 MiB |
| clang++ | variant | 500 | `kit::variant` 7.60 s, 690 MiB | `std::variant` 50.74 s, 5703 MiB |
| clang++ | type at a position | 10 | `kit::type_at` 0.06 s, 90 MiB | `std::tuple_element_t` 0.11 s, 95 MiB |
| clang++ | type at a position | 100 | `kit::type_at` 0.08 s, 95 MiB | `std::tuple_element_t` 0.26 s, 135 MiB |
| clang++ | type at a position | 500 | `kit::type_at` 0.49 s, 181 MiB | `std::tuple_element_t` 19.95 s, 4374 MiB |
| clang++ | enumeration | 10 | `KIT_ENUM` 0.61 s, 132 MiB | `enum class and switch` 0.17 s, 103 MiB |
| clang++ | enumeration | 100 | `KIT_ENUM` 0.66 s, 138 MiB | `enum class and switch` 0.18 s, 104 MiB |
| clang++ | enumeration | 500 | `KIT_ENUM` 1.01 s, 164 MiB | `enum class and switch` 0.22 s, 107 MiB |

So `tuple`, `variant` and `type_at` pay for themselves in long lists, and `type_at` in short ones, too. A program with a few small variants compiles faster with
`std::variant`, because `variant.hpp` needs the header `<memory>`. `KIT_ENUM` always costs more than a plain enumeration: 0.3 to 0.5 seconds for the first
one in a file, mostly for the headers. Most of the half hour that this command can need goes to the standard types with 500 elements, which also take up to
6 GB of memory; `--sizes 10 100` is done in a minute.

## Do the tests find faults?

`tests/faults.py` puts one fault after the other into a copy of the headers and runs the test that should find it. This is its output with GCC 13.3:

| Fault | Test | Found by |
|---|---|---|
| the capacity of an array forgets the size of its elements | `arrays` | GrowingArray.ManagesItsMemory |
| elements of the array itself are not recognized | `arrays` | GrowingArrayOf/0.TakesItsOwnElements, GrowingArrayOf/1.TakesItsOwnElements, GrowingArrayOf/2.TakesItsOwnElements and 2 more |
| elements behind a removed part are moved to a wrong place | `arrays` | GrowingArray.ReplacesParts |
| merging keeps equal values twice | `sorted` | SortedSet.MergesWithoutCountingTwice, SortedSet.TakesItsOwnValues, SortedSet.UsesOnlyTheOrder |
| a search ends one value too early | `sorted` | a static_assert |
| an exception of a generator is lost | `generators` | Generator.PassesExceptionsOn, Generator.YieldsAllOfAnother |
| advancing a finished generator resumes it | `generators` | the end of the program with -11 |
| a receiver that was removed is still called | `signals` | Emission.AllowsReceiversToEnd, Emission.CanBeNested |
| new receivers are called in the same emission | `signals` | Emission.CallsNewReceiversNextTime |
| a count is not compared with the rest of the data | `serialization` | ReadError.HasAKindAndAPosition, ReadError.NamesTheMember |
| the memory for reading is not limited | `hostile_data` | HostileData.CannotMultiplyItsSize |
| a count is cut | `serialization` | Format.HasCountsOfOtherSizes |
| the order of the bytes is ignored when writing | `serialization` | Format.HasCountsOfOtherSizes, Format.OfAlternatives, Format.OfNumbers and 2 more |
