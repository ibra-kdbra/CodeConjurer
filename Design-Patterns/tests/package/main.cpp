#include <patternkit/cloneable.hpp>
#include <patternkit/factory_registry.hpp>
#include <patternkit/history.hpp>
#include <patternkit/lazy.hpp>
#include <patternkit/shared_store.hpp>
#include <patternkit/signal.hpp>
#include <patternkit/state_machine.hpp>

#include <atomic>
#include <iostream>
#include <string>
#include <thread>

int main() {
    std::atomic<int> calls{0};
    patternkit::ConcurrentSignal<std::string> signal;
    const auto connection = signal.connect([&calls](const std::string&) { ++calls; });
    std::thread other([&signal] {
        signal.emit("a");
        signal.emit("b");
    });
    signal.emit("c");
    signal.emit("d");
    other.join();

    patternkit::ConcurrentSharedStore<std::string> store;
    const auto x = store.get("x");
    const auto y = store.get("y");
    const auto x_again = store.get("x");
    std::cout << calls << " calls, " << store.size() << " objects\n";
}
