// That a second object and a copy are errors of the compiler is tested in tests/compiler_errors.cpp, and the
// environment variable in tests/CMakeLists.txt: a process can make its choice only once.

#include "common/errors.hpp"
#include "creational/singleton.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <type_traits>

extern const patterns::singleton::Settings* const settings_seen_by_a;
extern const patterns::singleton::Settings* const settings_seen_by_b;
extern const std::string greeting_seen_by_a;
extern const std::string greeting_seen_by_b;

namespace {

using namespace patterns::singleton;

static_assert(!std::is_default_constructible_v<Settings>);
static_assert(!std::is_copy_constructible_v<Settings>);
static_assert(!std::is_copy_assignable_v<Settings>);

struct SmallLook : Look {
    std::string name() const override { return "small"; }
    std::string decorate(const std::string& text) const override { return text; }
};

/// Calls the function in 16 threads at the same moment and returns the results.
template <class Function>
auto in_16_threads(Function function) {
    std::vector<decltype(function())> results(16);
    std::atomic<bool> go{false};
    std::vector<std::thread> threads;
    for (auto& result : results) {
        threads.emplace_back([&go, &result, &function] {
            while (!go) std::this_thread::yield();
            result = function();
        });
    }
    go = true;
    for (std::thread& thread : threads) thread.join();
    return results;
}

// The global objects of this program have created the settings already. That the first use may come from 16 threads
// is shown by the example itself, which runs in a process of its own and counts the objects.
TEST(SingletonTest, ThereIsOneObjectForAllThreads) {
    for (const Settings* settings : in_16_threads([] { return &Settings::instance(); })) {
        EXPECT_EQ(settings, &Settings::instance());
    }
    EXPECT_EQ(Settings::instance().created(), 1);
}

TEST(SingletonTest, GlobalObjectsMayUseIt) {
    EXPECT_EQ(settings_seen_by_a, &Settings::instance());
    EXPECT_EQ(settings_seen_by_b, &Settings::instance());
    EXPECT_EQ(greeting_seen_by_a, "The language is English.");
    EXPECT_EQ(greeting_seen_by_b, "The language is English.");
}

TEST(SingletonTest, TheRegistryCreatesOneObjectForAllThreads) {
    LookRegistry registry;
    std::atomic<int> created{0};
    registry.add("small", [&created] {
        ++created;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));  // so that the others arrive meanwhile
        return std::make_unique<const SmallLook>();
    });
    const std::vector<const Look*> looks = in_16_threads([&registry] { return &registry.choose("small"); });
    for (const Look* look : looks) EXPECT_EQ(look, looks.front());
    EXPECT_EQ(created, 1);
}

TEST(SingletonTest, UnknownNamesListTheKnownOnes) {
    LookRegistry registry;
    registry.add("small", [] { return std::make_unique<const SmallLook>(); });
    registry.add("big", [] { return std::make_unique<const SmallLook>(); });
    // The name is compared as a text and not as an address.
    const std::string name = std::string("sm") + "all";
    EXPECT_EQ(support::message_of<patterns::InputError>([&] { registry.choose("green"); }),
              "PATTERNS_LOOK is \"green\"; known are big, small");
    const Look& look = registry.choose(name);  // after a mistake the next call tries again
    EXPECT_EQ(&registry.choose("big"), &look);  // the choice has been made
    EXPECT_THROW(registry.add("small", [] { return std::make_unique<const SmallLook>(); }), std::invalid_argument);
    EXPECT_THROW(registry.add("empty", nullptr), std::invalid_argument);

    LookRegistry broken;
    broken.add("small", [] { return nullptr; });
    EXPECT_THROW(broken.choose("small"), std::logic_error);
}

TEST(SingletonTest, WithoutThePattern) {
    PlainSettings settings;
    EXPECT_EQ(greeting(settings), greeting());
    settings.language = "Portuguese";  // which a test of code that uses Settings::instance() cannot do
    EXPECT_EQ(greeting(settings), "The language is Portuguese.");
}

}  // namespace
