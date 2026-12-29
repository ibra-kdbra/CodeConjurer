#include "support.hpp"

#include <kit/signal.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <thread>
#include <vector>

using kit::subscription;
using kit::subscriptions;

namespace {

static_assert(!std::is_copy_constructible_v<subscription> && std::is_nothrow_move_constructible_v<subscription>);
static_assert(!std::is_copy_constructible_v<kit::signal<int>> && std::is_nothrow_move_constructible_v<kit::signal<int>>);

int total = 0;
void add_to_total(int number) { total += number; }
struct counter {
    int count = 0;
    void add(int number) { count += number; }
    void look(int) const noexcept {}
    int get_and_add(int number) { return count += number; }
};

TEST(Signal, CallsReceiversInOrder)
{
    kit::signal<int> number;
    std::string out;
    {
        const subscription a = number.subscribe([&](int n) { out += "a" + std::to_string(n); });
        const subscription b = number.subscribe([&](int n) { out += "b" + std::to_string(n); });
        number.emit(1);
        EXPECT_EQ(out, "a1b1");
        EXPECT_EQ(number.size(), 2u);
    }
    number.emit(2);
    EXPECT_EQ(out, "a1b1") << "after the subscriptions ended nothing is called";
    EXPECT_TRUE(number.empty());
}

TEST(Signal, TakesEverythingThatCanBeCalled)
{
    kit::signal<int> number;
    counter object;
    const counter constant;
    std::function<void(int)> function = add_to_total;
    int calls = 0;
    subscriptions all;
    all += number.subscribe(add_to_total);
    all += number.subscribe(&add_to_total);
    all += number.subscribe(function);
    all += number.subscribe([state = 0, &calls](int) mutable { calls = ++state; });
    all += number.subscribe([only = std::make_unique<int>(5)](int each) { total += *only * each; });
    all += number.subscribe(object, &counter::add);
    all += number.subscribe(object, &counter::get_and_add);
    all += number.subscribe(constant, &counter::look);
    total = 0;
    number(3);
    number(4);
    EXPECT_EQ(total, 7 * 3 + 5 * 7);
    EXPECT_EQ(object.count, 14);
    EXPECT_EQ(calls, 2);
    EXPECT_EQ(all.size(), 8u);
    all.clear();
    EXPECT_TRUE(number.empty());
    kit::signal<> nothing;
    const subscription one = nothing.subscribe([&] { ++calls; });
    nothing.emit();
    EXPECT_EQ(calls, 3);
}

struct counts_copies {
    static inline int copies = 0;
    std::string text = "text";
    counts_copies() = default;
    counts_copies(const counts_copies& other) : text(other.text) { ++copies; }
    counts_copies(counts_copies&&) = default;
};
TEST(Signal, PassesArgumentsWithoutCopies)
{
    kit::signal<counts_copies> value;
    std::string seen;
    subscriptions all;
    all += value.subscribe([&](const counts_copies& each) { seen += each.text; });
    all += value.subscribe([&](const auto& each) { seen += each.text; });
    counts_copies::copies = 0;
    value.emit(counts_copies());
    EXPECT_EQ(counts_copies::copies, 0);
    // Receivers that take a value get a copy each, so nobody gets one that another has moved away.
    all += value.subscribe([&](counts_copies each) { seen = std::move(each.text); });
    all += value.subscribe([&](counts_copies each) { seen += std::move(each.text); });
    value.emit(counts_copies());
    EXPECT_EQ(seen, "texttext");
    EXPECT_EQ(counts_copies::copies, 2);

    kit::signal<std::string&, const int&> references;
    all += references.subscribe([](std::string& text, const int& number) { text += std::to_string(number); });
    all += references.subscribe([](std::string& text, int number) { text += std::to_string(number + 1); });
    std::string text;
    references.emit(text, 1);
    EXPECT_EQ(text, "12");
    kit::signal<std::unique_ptr<int>> pointer;
    int sum = 0;
    all += pointer.subscribe([&](const std::unique_ptr<int>& each) { sum += *each; });
    all += pointer.subscribe([&](const auto& each) { sum += *each; });
    pointer.emit(std::make_unique<int>(4));
    EXPECT_EQ(sum, 8);
}

TEST(Subscription, EndsAtEachPoint)
{
    kit::signal<> event;
    std::vector<int> calls(5);
    for (std::size_t ended = 0; ended < 5; ++ended) {
        std::vector<subscription> all;
        for (std::size_t i = 0; i < 5; ++i)
            all.push_back(event.subscribe([&calls, i] { ++calls[i]; }));
        EXPECT_TRUE(all[ended].is_connected());
        all[ended].reset();
        all[ended].reset();
        EXPECT_FALSE(all[ended].is_connected());
        event();
        EXPECT_EQ(event.size(), 4u);
    }
    EXPECT_EQ(calls, std::vector<int>(5, 4));
    subscription moved;
    EXPECT_FALSE(moved.is_connected());
    {
        subscription first = event.subscribe([&] { ++calls[0]; });
        moved = std::move(first);
        EXPECT_FALSE(first.is_connected());
    }
    event();
    EXPECT_EQ(calls[0], 5);
    moved = event.subscribe([&] { ++calls[1]; });
    event();
    EXPECT_EQ(calls[0], 5) << "the old subscription ended when it was replaced";
    EXPECT_EQ(calls[1], 5);
}

TEST(Signal, CanEndBeforeItsSubscriptions)
{
    subscription left;
    {
        kit::signal<int> number;
        left = number.subscribe(add_to_total);
        EXPECT_TRUE(left.is_connected());
    }
    EXPECT_FALSE(left.is_connected());
    left.reset();
}

TEST(Signal, MovesWithItsReceivers)
{
    int calls = 0;
    kit::signal<int> first;
    subscription a = first.subscribe([&](int number) { calls += number; });
    kit::signal<int> second = std::move(first);
    EXPECT_TRUE(first.empty());
    first.emit(100);
    second.emit(1);
    EXPECT_EQ(calls, 1);
    const subscription again = first.subscribe([&](int number) { calls += 10 * number; });
    first.emit(1);
    EXPECT_EQ(calls, 11) << "a signal that was moved from can be used again";
    a.reset();
    EXPECT_TRUE(second.empty()) << "the subscription follows the signal";
    second = std::move(first);
    second.emit(1);
    EXPECT_EQ(calls, 21);
}

// ---- changes during an emission ----

TEST(Emission, AllowsReceiversToEnd)
{
    // Receiver `actor` of 4 ends the subscription of `victim`, for all pairs.
    for (std::size_t actor = 0; actor < 4; ++actor)
        for (std::size_t victim = 0; victim < 4; ++victim) {
            kit::signal<> event;
            std::vector<subscription> all(4);
            std::string calls;
            for (std::size_t i = 0; i < 4; ++i)
                all[i] = event.subscribe([&, i, text = std::string(50, 'x')] {
                    calls += static_cast<char>('0' + i);
                    if (i == actor)
                        all[victim].reset();
                    EXPECT_EQ(text.size(), 50u) << "the receiver exists until it returns";
                });
            event();
            std::string expected = "0123";
            if (victim > actor)
                expected.erase(victim, 1);
            EXPECT_EQ(calls, expected) << actor << victim;
            EXPECT_EQ(event.size(), 3u);
        }
}

TEST(Emission, CallsNewReceiversNextTime)
{
    kit::signal<> event;
    subscriptions all;
    std::string calls;
    all += event.subscribe([&] {
        calls += 'a';
        for (int i = 0; i < 20; ++i)
            all += event.subscribe([&] { calls += 'n'; });
    });
    all += event.subscribe([&] { calls += 'b'; });
    event();
    EXPECT_EQ(calls, "ab");
    calls.clear();
    event();
    EXPECT_EQ(calls, "ab" + std::string(20, 'n'));
}

TEST(Emission, CanBeNested)
{
    kit::signal<int> number;
    subscriptions all;
    std::string calls;
    subscription last;
    all += number.subscribe([&](int depth) {
        calls += 'a';
        if (depth > 0)
            number.emit(depth - 1);
        else
            last.reset();
    });
    all += number.subscribe([&](int depth) { calls += static_cast<char>('0' + depth); });
    last = number.subscribe([&](int) { calls += 'x'; });
    number.emit(3);
    EXPECT_EQ(calls, "aaaa0123");
    EXPECT_EQ(number.size(), 2u);
}

TEST(Emission, SurvivesTheEndOfTheSignal)
{
    auto event = std::make_unique<kit::signal<>>();
    int calls = 0;
    subscriptions all;
    all += event->subscribe([&] { ++calls; });
    all += event->subscribe([&] {
        ++calls;
        event.reset();
    });
    all += event->subscribe([&] { ++calls; });
    event->emit();
    EXPECT_EQ(calls, 2) << "the receivers behind belong to a signal that is gone";
    all.clear();

    kit::signal<> first;
    kit::signal<> second;
    int first_calls = 0;
    const subscription a = first.subscribe([&] {
        if (++first_calls == 1)
            second = std::move(first);
    });
    const subscription b = first.subscribe([&] { ++first_calls; });
    first();
    EXPECT_EQ(first_calls, 2) << "the emission goes on, although the receivers belong to another signal now";
    second();
    EXPECT_EQ(first_calls, 4);
    EXPECT_TRUE(a.is_connected() && b.is_connected());
    EXPECT_EQ(second.size(), 2u);
}

struct owns_its_subscription {
    subscription own;
    int* ended;
    ~owns_its_subscription() { ++*ended; }
};
TEST(Emission, TakesReceiversThatOwnTheirSubscription)
{
    int ended = 0;
    {
        kit::signal<> event;
        auto owner = std::make_shared<owns_its_subscription>();
        owner->ended = &ended;
        owner->own = event.subscribe([owner] {});
        owner.reset();
        event();
        EXPECT_EQ(ended, 0);
    }
    EXPECT_EQ(ended, 1);
    kit::signal<> event;
    auto owner = std::make_shared<owns_its_subscription>();
    owner->ended = &ended;
    owner->own = event.subscribe([owner, inside = owner.get()] {
        inside->own.reset();
        EXPECT_EQ(*inside->ended, 1) << "still there while it runs";
    });
    owner.reset();
    event();
    EXPECT_EQ(ended, 2);
}

TEST(Emission, PassesExceptionsOn)
{
    kit::signal<bool> event;
    std::string calls;
    subscriptions all;
    subscription thrower;
    all += event.subscribe([&](bool) { calls += 'a'; });
    thrower = event.subscribe([&](bool fails) {
        if (fails) {
            all += event.subscribe([&](bool) { calls += 'n'; });
            thrower.reset();
            throw planned_failure();
        }
        calls += 't';
    });
    all += event.subscribe([&](bool) { calls += 'b'; });
    EXPECT_THROW(event.emit(true), planned_failure);
    EXPECT_EQ(calls, "a") << "the emission ends";
    event.emit(false);
    EXPECT_EQ(calls, "aabn") << "the signal stays usable";
    EXPECT_EQ(event.size(), 3u);
}

TEST(Emission, ManyChangesAtOnce)
{
    unsigned state = 1;
    const auto random = [&](unsigned below) { return (state = state * 1103515245u + 12345u) / 65536u % below; };
    kit::signal<int> number;
    std::vector<subscription> all;
    long calls = 0;
    const std::function<void(int)> receiver = [&](int depth) {
        ++calls;
        if (random(4) == 0 && all.size() < 200)
            all.push_back(number.subscribe(std::ref(receiver)));
        if (random(4) == 0 && !all.empty())
            all[random(static_cast<unsigned>(all.size()))].reset();
        if (random(8) == 0 && depth > 0)
            number.emit(depth - 1);
    };
    for (int round = 0; round < 300; ++round) {
        all.push_back(number.subscribe(std::ref(receiver)));
        number.emit(2);
        std::size_t connected = 0;
        for (const subscription& each : all)
            connected += each.is_connected();
        ASSERT_EQ(number.size(), connected);
        if (all.size() >= 200)
            all.erase(all.begin(), all.begin() + 150);
    }
    EXPECT_GT(calls, 300);
}

TEST(Signal, IsIndependentInOtherThreads)
{
    const auto work = [](int* result) {
        for (int round = 0; round < 200; ++round) {
            kit::signal<int> number;
            subscriptions all;
            for (int i = 0; i < 10; ++i)
                all += number.subscribe([&all, &number, result](int each) {
                    *result += each;
                    if (all.size() < 20)
                        all += number.subscribe([](int) {});
                });
            number.emit(1);
        }
    };
    int first = 0;
    int second = 0;
    std::thread a(work, &first);
    std::thread b(work, &second);
    a.join();
    b.join();
    EXPECT_EQ(first, 2000);
    EXPECT_EQ(second, 2000);
}

} // namespace
