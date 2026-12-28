// Compares each block with the same work written by hand. Prints nanoseconds for one operation: the smallest of
// several runs, because everything that disturbs a measurement makes it longer.
//
//   blocks_benchmark [operations]

#include <patternkit/cloneable.hpp>
#include <patternkit/factory_registry.hpp>
#include <patternkit/history.hpp>
#include <patternkit/lazy.hpp>
#include <patternkit/shared_store.hpp>
#include <patternkit/signal.hpp>
#include <patternkit/state_machine.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

std::size_t operations = 2'000'000;
volatile long long sink = 0;  // the compiler must not remove the work

template <class Work>
double nanoseconds(Work work) {
    double best = 1e30;
    for (int run = 0; run < 7; ++run) {
        const auto start = std::chrono::steady_clock::now();
        long long sum = 0;
        for (std::size_t i = 0; i < operations; ++i) sum += work(static_cast<long long>(i));
        const std::chrono::duration<double, std::nano> time = std::chrono::steady_clock::now() - start;
        sink = sink + sum;
        best = std::min(best, time.count() / static_cast<double>(operations));
    }
    return best;
}

template <class ByHand, class Block>
void compare(const char* name, ByHand by_hand, Block block) {
    std::cout << std::left << std::setw(50) << name << std::right << std::fixed << std::setprecision(1) << std::setw(8)
              << nanoseconds(by_hand) << std::setw(8) << nanoseconds(block) << std::endl;
}

struct Shape {
    virtual ~Shape() = default;
    virtual long long area() const = 0;
    virtual std::unique_ptr<Shape> clone() const = 0;
};
struct Square : Shape {
    explicit Square(long long side_) : side(side_) {}
    long long area() const override { return side * side; }
    std::unique_ptr<Shape> clone() const override { return std::make_unique<Square>(*this); }
    long long side;
};
/// A second class, so that the compiler cannot guess which functions are called.
struct Strip : Shape {
    explicit Strip(long long length_) : length(length_) {}
    long long area() const override { return length; }
    std::unique_ptr<Shape> clone() const override { return std::make_unique<Strip>(*this); }
    long long length;
};

enum class State { idle, busy, done };
enum class Event { start, finish, reset };

State next_state(State state, Event event) {
    switch (state) {
        case State::idle: return event == Event::start ? State::busy : state;
        case State::busy: return event == Event::finish ? State::done : event == Event::reset ? State::idle : state;
        case State::done: break;
    }
    return event == Event::reset ? State::idle : state;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        const std::string wanted = argv[1];
        const auto [end, error] = std::from_chars(wanted.data(), wanted.data() + wanted.size(), operations);
        if (argc > 2 || error != std::errc() || end != wanted.data() + wanted.size() || operations < 1 ||
            operations > 1'000'000'000) {
            std::cerr << "usage: blocks_benchmark [operations, from 1 to 1000000000]\n";
            return 2;
        }
    }
    std::cout << "nanoseconds for one operation                      by hand   block\n";

    long long received = 0;
    const auto receive = [&received](long long value) { received += value; };
    std::vector<std::function<void(long long)>> functions(4, receive);
    patternkit::Signal<long long> signal;
    patternkit::ConcurrentSignal<long long> concurrent_signal;
    std::vector<patternkit::Connection> connections;
    for (int i = 0; i < 4; ++i) {
        connections.push_back(signal.connect(receive));
        connections.push_back(concurrent_signal.connect(receive));
    }
    const auto call_all = [&](long long i) {
        for (const auto& function : functions) function(i);
        return received;
    };
    compare("Signal, 4 receivers / vector of std::function", call_all, [&](long long i) {
        signal.emit(i);
        return received;
    });
    std::mutex mutex;
    compare("ConcurrentSignal, 4 receivers / the same, locked",
            [&](long long i) {
                const std::lock_guard<std::mutex> lock(mutex);
                return call_all(i);
            },
            [&](long long i) {
                concurrent_signal.emit(i);
                return received;
            });

    struct Change {
        std::function<void(long long&)> apply;
        std::function<void(long long&)> revert;
    };
    long long number = 0;
    std::vector<Change> changes;
    patternkit::History<long long> history(number);
    compare("History, run and undo / vector of two functions",
            [&](long long i) {
                changes.push_back({[i](long long& n) { n += i; }, [i](long long& n) { n -= i; }});
                changes.back().apply(number);
                changes.back().revert(number);
                changes.pop_back();
                return number;
            },
            [&](long long i) {
                history.run([i](long long& n) { n += i; }, [i](long long& n) { n -= i; });
                history.undo();
                return number;
            });

    std::map<std::string, std::unique_ptr<Shape> (*)(long long), std::less<>> makers;
    makers["square"] = [](long long side) -> std::unique_ptr<Shape> { return std::make_unique<Square>(side); };
    patternkit::FactoryRegistry<Shape(long long)> registry;
    registry.add<Square>("square");
    compare("FactoryRegistry, create / std::map of functions",
            [&](long long i) { return makers.find("square")->second(i % 1000)->area(); },
            [&](long long i) { return registry.create("square", i % 1000)->area(); });

    std::unordered_map<long long, std::shared_ptr<const long long>> objects;
    patternkit::SharedStore<long long> store;
    patternkit::ConcurrentSharedStore<long long> concurrent_store;
    std::vector<std::shared_ptr<const long long>> keep;
    for (long long i = 0; i < 100; ++i) {
        keep.push_back(objects[i] = std::make_shared<const long long>(i));
        keep.push_back(store.get(i));
        keep.push_back(concurrent_store.get(i));
    }
    const auto look_up = [&](long long i) { return *std::shared_ptr<const long long>(objects.find(i % 100)->second); };
    compare("SharedStore, value exists / std::unordered_map", look_up, [&](long long i) { return *store.get(i % 100); });
    compare("ConcurrentSharedStore, exists / the same, locked",
            [&](long long i) {
                const std::lock_guard<std::mutex> lock(mutex);
                return look_up(i);
            },
            [&](long long i) { return *concurrent_store.get(i % 100); });

    State state = State::idle;
    const Event events[] = {Event::start, Event::finish, Event::reset, Event::finish};
    using Table = patternkit::TransitionTable<State, Event>;
    Table table({State::idle, State::busy, State::done}, {Event::start, Event::finish, Event::reset});
    for (const State from : {State::idle, State::busy, State::done}) {
        for (const Event event : {Event::start, Event::finish, Event::reset}) table.on(from, event, next_state(from, event));
    }
    patternkit::StateMachine<State, Event> machine(table, State::idle);
    compare("StateMachine, one event / switch",
            [&](long long i) {
                state = next_state(state, events[i & 3]);
                return static_cast<long long>(state);
            },
            [&](long long i) {
                machine.handle(events[i & 3]);
                return static_cast<long long>(machine.state());
            });

    std::vector<std::unique_ptr<Shape>> pointers;
    std::vector<patternkit::Cloneable<Shape>> cloneables;
    for (int size = 1; size <= 2; ++size) {
        pointers.push_back(std::make_unique<Square>(size));
        pointers.push_back(std::make_unique<Strip>(size));
        cloneables.emplace_back(Square(size));
        cloneables.emplace_back(Strip(size));
    }
    const auto at = [](long long i) { return static_cast<std::size_t>(i & 3); };
    compare("Cloneable, call / std::unique_ptr", [&](long long i) { return pointers[at(i)]->area(); },
            [&](long long i) { return cloneables[at(i)]->area(); });
    compare("Cloneable, copy / clone() by hand",
            [&](long long i) {
                const std::unique_ptr<Shape> copy = pointers[at(i)]->clone();
                return copy->area();
            },
            [&](long long i) {
                const patternkit::Cloneable<Shape> copy = cloneables[at(i)];
                return copy->area();
            });

    std::optional<long long> optional;
    patternkit::Lazy<long long> lazy([] { return 5LL; });
    patternkit::ConcurrentLazy<long long> concurrent_lazy([] { return 5LL; });
    const auto by_optional = [&](long long i) {
        if (!optional) optional = 5;
        return *optional + i;
    };
    compare("Lazy, value exists / std::optional", by_optional, [&](long long i) { return lazy.get() + i; });
    std::once_flag once;
    long long value = 0;
    compare("ConcurrentLazy, value exists / std::call_once",
            [&](long long i) {
                std::call_once(once, [&value] { value = 5; });
                return value + i;
            },
            [&](long long i) { return concurrent_lazy.get() + i; });
}
