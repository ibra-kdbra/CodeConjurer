# patternkit: building blocks for your own programs

Seven ready-made parts for nine of the patterns. The library consists of headers only and needs nothing but a C++17 compiler, its standard library and the threads of the system.

| Block | Pattern | Header |
|---|---|---|
| [Signal](#signal) | Observer | [signal.hpp](include/patternkit/signal.hpp) |
| [History](#history) | Command, Memento | [history.hpp](include/patternkit/history.hpp) |
| [FactoryRegistry](#factoryregistry) | Factory Method, Abstract Factory | [factory_registry.hpp](include/patternkit/factory_registry.hpp) |
| [SharedStore](#sharedstore) | Flyweight | [shared_store.hpp](include/patternkit/shared_store.hpp) |
| [StateMachine](#statemachine) | State | [state_machine.hpp](include/patternkit/state_machine.hpp) |
| [Cloneable](#cloneable) | Prototype | [cloneable.hpp](include/patternkit/cloneable.hpp) |
| [Lazy](#lazy) | Proxy | [lazy.hpp](include/patternkit/lazy.hpp) |

The comments in the headers are the complete reference; this page gives an overview and one example for each block. The examples are in [examples](examples); the build puts them as `example_signal`, `example_history` and so on into `build/bin`.

## Using it

Install the project (see [the main page](../README.md#build)). A program of your own then needs these lines:

<!-- file: tests/package/CMakeLists.txt -->
```cmake
# A project that knows nothing of the pattern collection but the installed package.
cmake_minimum_required(VERSION 3.16)
project(user_of_patternkit LANGUAGES CXX)

find_package(patternkit 1.0 REQUIRED)

add_executable(user_program main.cpp)
target_link_libraries(user_program PRIVATE patternkit::patternkit)
```

If the project is installed in a folder that CMake does not search, name it with `-DCMAKE_PREFIX_PATH=FOLDER`. It is also possible to copy the folder `include/patternkit` and to put `include` into the search path of the compiler.

Rules for all blocks:

- Your own functions may throw. Each block says below what has happened by then.
- Using an empty object is an exception or defined to do nothing, never undefined behaviour.
- Only the types whose name begins with `Concurrent` can be used by several threads at once. For the others the usual rule applies: either several threads that only read, or one that writes. Three things count as writing although they do not look like it: `emit()` of a `Signal`, the first question to a `Lazy`, and the release of a handle of a `SharedStore`.

## Signal

`Signal<Args...>` calls all functions that are connected to it. `connect()` returns a `Connection`, and the function stays connected for as long as this object lives. Signal and connections can be destroyed in any order.

<!-- file: kit/examples/signal.cpp -->
```cpp
#include <patternkit/signal.hpp>

#include <iostream>
#include <string>

int main() {
    patternkit::Signal<std::string, int> sold;  // what was sold, and how many

    int total = 0;
    const patternkit::Connection count = sold.connect([&total](const std::string&, int number) { total += number; });
    {
        const patternkit::Connection print = sold.connect(
            [](const std::string& thing, int number) { std::cout << number << " x " << thing << '\n'; });
        sold.emit("apple", 3);
    }  // the end of `print` disconnects its function
    sold.emit("pear", 2);
    std::cout << "total: " << total << '\n';
}
```

```console
$ example_signal
3 x apple
total: 5
```

- During a message, functions may connect and disconnect themselves and others, emit the signal again and even destroy it. A function that is disconnected is not called any more. A new one gets the next message. All others get each message exactly once, in the order of connecting.
- If functions throw, the others are called nevertheless; after that `emit()` throws the first exception.
- `release()` keeps the function connected until the end of the signal. An empty function is refused with `std::bad_function_call`.
- `ConcurrentSignal` can be used by several threads at the same time. Its `disconnect()` waits until no thread is inside the function any more, so that everything the function uses can be destroyed afterwards. Do not call it while you hold a lock that the function needs. Inside a message it does not wait, because two functions could then wait for each other for ever.

## History

`History<Target>` remembers changes of an object, with undo, redo, macros, a limit and a mark for "saved". A change is a pair of functions, or an object of a class derived from `Command<Target>`; such commands can also merge with the one after them, for instance to undo a whole word instead of single letters.

<!-- file: kit/examples/history.cpp -->
```cpp
#include <patternkit/history.hpp>

#include <iostream>
#include <string>

int main() {
    std::string text = "tea";
    patternkit::History<std::string> history(text, 100);
    const auto append = [&history](const std::string& more) {
        history.run([more](std::string& t) { t += more; },
                    [more](std::string& t) { t.resize(t.size() - more.size()); });
    };

    append(" and");
    {
        patternkit::History<std::string>::Macro macro(history);
        append(" some");
        append(" cake");
        macro.commit();  // without this line both changes would be taken back here
    }
    std::cout << text << '\n';
    history.undo();  // one step: the whole macro
    std::cout << text << '\n';
    history.redo();
    history.mark_saved();
    history.undo();
    std::cout << text << (history.is_saved() ? "" : " (not saved)") << '\n';
}
```

```console
$ example_history
tea and some cake
tea and
tea and (not saved)
```

- `undo()` and `redo()` return false if there is nothing to do. A new change drops what could be redone.
- A change that throws is not remembered. If a step in the middle of a macro fails, the steps before it are repaired. Both functions of a change have to leave the target as it was if they throw.
- If the repair fails as well, `HistoryLost` is thrown with the first exception nested in it, and the history is empty.
- `is_saved()` is also right after undo, redo and forgotten steps.
- Commands that use the history they are in, even if they only ask it for the number of steps, and undo during an open macro are a `std::logic_error`.

## FactoryRegistry

`FactoryRegistry<Product(Args...), Key>` creates objects by a key that is known only when the program runs.

<!-- file: kit/examples/factory_registry.cpp -->
```cpp
#include <patternkit/factory_registry.hpp>

#include <iostream>

struct Shape {
    virtual ~Shape() = default;
    virtual double area() const = 0;
};
struct Square : Shape {
    explicit Square(double side_) : side(side_) {}
    double area() const override { return side * side; }
    double side;
};
struct Disc : Shape {
    explicit Disc(double radius_) : radius(radius_) {}
    double area() const override { return 3.14159 * radius * radius; }
    double radius;
};

int main() {
    patternkit::FactoryRegistry<Shape(double)> shapes;  // created from one number, found by a std::string
    shapes.add<Square>("square");
    shapes.add("disc", [](double diameter) { return std::make_unique<Disc>(diameter / 2); });

    for (const std::string& name : shapes.keys()) std::cout << name << ": " << shapes.create(name, 2)->area() << '\n';
    try {
        shapes.create("star", 2);
    } catch (const patternkit::UnknownKey& error) {
        std::cout << error.what() << '\n';
    }
}
```

```console
$ example_factory_registry
disc: 3.14159
square: 4
nothing is registered under "star"
```

- Without a second argument the key is a `std::string`. Every type that can be ordered is possible.
- Registering a key twice, or an empty function, is a `std::invalid_argument`; the registry stays as it was.
- `create()` throws `UnknownKey`, or whatever the function or the constructor throws.
- A function may change the registry while it creates an object. It may even replace itself, for instance by one that it has loaded at the first use.

## SharedStore

`SharedStore<T>` gives out handles to objects. Equal values share one object, and it is released together with its last handle.

<!-- file: kit/examples/shared_store.cpp -->
```cpp
#include <patternkit/shared_store.hpp>

#include <iostream>
#include <string>

int main() {
    patternkit::SharedStore<std::string> names;
    const auto a = names.get("a name that is too long to be stored without extra memory");
    {
        const auto b = names.get("a name that is too long to be stored without extra memory");
        const auto c = names.get("another name");
        std::cout << (a == b ? "same object" : "two objects") << ", " << names.size() << " in use\n";
    }
    std::cout << names.size() << " in use, " << names.created() << " created for " << names.requests()
              << " requests\n";
}
```

```console
$ example_shared_store
same object, 2 in use
1 in use, 2 created for 3 requests
```

- `T` needs a hash and a comparison, either `std::hash` and `==` or your own as the second and third argument.
- The value is copied only if there is no equal one yet. If the copy fails, the store is unchanged.
- Handles stay valid when the store is gone.
- With `ConcurrentSharedStore` several threads can ask for objects and release them at the same time.

## StateMachine

`TransitionTable<State, Event, Context...>` contains the rules, `StateMachine` follows them. Many machines can share one table.

<!-- file: kit/examples/state_machine.cpp -->
```cpp
#include <patternkit/state_machine.hpp>

#include <iostream>

enum class Lamp { off, on, broken };
enum class Event { press, fall };

int main() {
    using Table = patternkit::TransitionTable<Lamp, Event>;
    Table table({Lamp::off, Lamp::on, Lamp::broken}, {Event::press, Event::fall});
    table.on(Lamp::off, Event::press, Lamp::on)
        .on(Lamp::on, Event::press, Lamp::off)
        .on(Lamp::on, Event::fall, Lamp::broken)
        .stay(Lamp::broken, Event::press, [] { std::cout << "click, but no light\n"; })
        .stay(Lamp::broken, Event::fall)
        .entering(Lamp::on, [] { std::cout << "light\n"; })
        .leaving(Lamp::on, [] { std::cout << "darkness\n"; });
    std::cout << "pairs without a rule: " << table.gaps().size() << '\n';  // what if it falls while it is off?
    table.on(Lamp::off, Event::fall, Lamp::broken);
    std::cout << "pairs without a rule: " << table.gaps().size() << '\n';

    patternkit::StateMachine<Lamp, Event> lamp(table, Lamp::off);
    for (const Event event : {Event::press, Event::fall, Event::press}) lamp.handle(event);
    std::cout << (lamp.state() == Lamp::broken ? "broken" : "in order") << '\n';
}
```

```console
$ example_state_machine
pairs without a rule: 1
pairs without a rule: 0
light
darkness
click, but no light
broken
```

- `gaps()` lists all pairs of state and event without a rule. A test of your program should check that it is empty. A machine that meets such a pair throws `MissingTransition` and keeps its state.
- A second rule for the same pair and states that are not in the list are refused with `std::invalid_argument`.
- An event that an action raises waits until the present one is done. An action must not destroy the machine.
- If an action throws, the machine is still in the old state, unless the new one was being entered already. Waiting events are dropped.
- `Context...` are the types of objects that `handle()` passes on to the actions; without them the actions take no arguments, as here.

## Cloneable

`Cloneable<Base>` is a value that contains an object of any class derived from `Base`. A copy of the value has a copy of the whole object, with its full type.

<!-- file: kit/examples/cloneable.cpp -->
```cpp
#include <patternkit/cloneable.hpp>

#include <iostream>
#include <string>
#include <vector>

struct Animal {
    virtual ~Animal() = default;
    virtual std::string says() const = 0;
};
struct Dog : Animal {
    std::string says() const override { return name + " barks"; }
    std::string name = "Rex";
};
struct Cat : Animal {
    std::string says() const override { return "a cat says nothing"; }
};

int main() {
    std::vector<patternkit::Cloneable<Animal>> animals = {Dog(), Cat()};
    const std::vector<patternkit::Cloneable<Animal>> copies = animals;  // copies the animals, not pointers to them
    dynamic_cast<Dog&>(*animals.front()).name = "Bella";
    std::cout << animals.front()->says() << '\n';
    for (const auto& animal : copies) std::cout << animal->says() << '\n';
}
```

```console
$ example_cloneable
Bella barks
Rex barks
a cat says nothing
```

- The classes need a copy constructor, but neither `clone()` nor a virtual destructor.
- An object whose real class is derived from the type that the compiler sees would be cut; this is refused with `std::invalid_argument`.
- Access to an empty value is a `std::logic_error`. If a copy fails, the value on the left side keeps its object.

## Lazy

`Lazy<T>` creates its value at the first use, and only once.

<!-- file: kit/examples/lazy.cpp -->
```cpp
#include <patternkit/lazy.hpp>

#include <iostream>
#include <numeric>
#include <vector>

int main() {
    int calls = 0;
    patternkit::Lazy<std::vector<int>> table([&calls] {
        ++calls;
        std::vector<int> numbers(1000);
        std::iota(numbers.begin(), numbers.end(), 1);
        return numbers;
    });
    std::cout << "created: " << (table.created() ? "yes" : "no") << '\n';
    std::cout << "last number: " << table->back() << ", first number: " << table->front() << '\n';
    std::cout << "calls: " << calls << '\n';
}
```

```console
$ example_lazy
created: no
last number: 1000, first number: 1
calls: 1
```

- If the function throws, the exception reaches the caller, nothing is stored, and the next use tries again.
- A function that asks for the value it is just creating gets a `std::logic_error`.
- With `ConcurrentLazy` several threads can ask at the same time. One of them creates the value, the others wait.
- The value lies inside the object, so a `Lazy` can be neither copied nor moved.

## What the comfort costs

The program `blocks_benchmark` compares each block with a short version of the same work written by hand. Measured on a virtual machine with an Intel Xeon at 2.1 GHz under Linux, with GCC 13.3 and the build type Release, which means `-O3`. Other programs used the machine at the same time, so each number is the lowest one of 14 runs of the program:

```text
nanoseconds for one operation                      by hand   block
Signal, 4 receivers / vector of std::function          7.1     6.9
ConcurrentSignal, 4 receivers / the same, locked       7.6    45.7
History, run and undo / vector of two functions        9.2    17.6
FactoryRegistry, create / std::map of functions       16.3    16.6
SharedStore, value exists / std::unordered_map         3.2     9.7
ConcurrentSharedStore, exists / the same, locked       5.8    11.9
StateMachine, one event / switch                       0.5     3.8
Cloneable, call / std::unique_ptr                      1.1     1.1
Cloneable, copy / clone() by hand                     12.0    12.6
Lazy, value exists / std::optional                     0.2     0.2
ConcurrentLazy, value exists / std::call_once          1.6     0.4
```

How to read it:

- The versions by hand do less. The vector of functions cannot be changed during a call, the `switch` has no actions and no check for gaps, and the vector of changes knows neither macros nor a saved state.
- `ConcurrentSignal` pays for calling the functions without a lock. The version by hand holds its lock meanwhile, so a function that connects another one would wait for ever. The block counts for each function the threads that are inside it, so that `disconnect()` can wait for them.
- The numbers depend on the machine; run `build/bin/blocks_benchmark` to get your own.
