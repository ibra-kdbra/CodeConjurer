#include "behavioral/lessons.hpp"
#include "behavioral/state.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

namespace {

using namespace patterns::state;

support::Result run(const std::string& events) {
    return support::run({patterns::behavioral_lessons()}, {"run", "state", "--events", events});
}

TEST(StateTest, EveryPairOfStateAndEvent) {
    const std::vector<Event> to_locked;
    const std::vector<Event> to_unlocked = {Event::coin};
    const std::vector<Event> to_broken = {Event::failure};
    const struct {
        const std::vector<Event>& way;
        Event event;
        const State& after;
        const char* remark;
    } pairs[] = {
        {to_locked, Event::coin, unlocked(), "the arm is released"},
        {to_locked, Event::push, locked(), "the bell rings"},
        {to_locked, Event::failure, out_of_order(), "the light goes out"},
        {to_locked, Event::repair, locked(), "there is nothing to repair"},
        {to_unlocked, Event::coin, unlocked(), "the coin comes back"},
        {to_unlocked, Event::push, locked(), "one person passes"},
        {to_unlocked, Event::failure, out_of_order(), "the light goes out"},
        {to_unlocked, Event::repair, unlocked(), "there is nothing to repair"},
        {to_broken, Event::coin, out_of_order(), "the coin comes back"},
        {to_broken, Event::push, out_of_order(), "the arm does not move"},
        {to_broken, Event::failure, out_of_order(), "it is broken already"},
        {to_broken, Event::repair, locked(), "the light is on again"},
    };
    static_assert(sizeof pairs / sizeof pairs[0] == 3 * 4);
    for (const auto& pair : pairs) {
        std::string remark;
        const State* before = nullptr;
        Turnstile turnstile([&](const State& from, const State&, const std::string& text) {
            before = &from;
            remark = text;
        });
        for (const Event event : pair.way) turnstile.handle(event);
        const State& start = turnstile.state();
        turnstile.handle(pair.event);
        EXPECT_EQ(&turnstile.state(), &pair.after) << start.name() << ", " << pair.remark;
        EXPECT_EQ(before, &start);
        EXPECT_EQ(remark, pair.remark);
    }
}

TEST(StateTest, SceneOfTheReadme) {
    EXPECT_EQ(run("coin,push,push").out,
              "start: locked\n"
              "coin     locked -> unlocked: the arm is released\n"
              "push     unlocked -> locked: one person passes\n"
              "push     stays locked: the bell rings\n");
}

TEST(StateTest, UnknownEventsAreFoundBeforeTheStart) {
    for (const char* events : {"coin,pull", "", "coin,,push", "coin,", "Coin", "coin, push"}) {
        const auto result = run(events);
        EXPECT_EQ(result.status, 1) << events;
        EXPECT_EQ(result.out, "") << events;
        EXPECT_TRUE(support::contains(result.err, "known are coin, push, failure, repair"));
    }
}

TEST(StateTest, EventsDuringAReactionWait) {
    std::vector<std::string> order;
    Turnstile* self = nullptr;
    Turnstile turnstile([&](const State& before, const State& after, const std::string&) {
        order.push_back(before.name() + ">" + after.name());
        if (order.size() == 1) {
            self->handle(Event::push);
            self->handle(Event::failure);
            EXPECT_EQ(&self->state(), &unlocked());  // not handled yet
        }
    });
    self = &turnstile;
    turnstile.handle(Event::coin);
    EXPECT_EQ(order, (std::vector<std::string>{"locked>unlocked", "unlocked>locked", "locked>out of order"}));
}

TEST(StateTest, AFailingListenerLeavesTheNewState) {
    bool fail = true;
    Turnstile* self = nullptr;
    Turnstile turnstile([&](const State&, const State&, const std::string&) {
        if (!fail) return;
        self->handle(Event::push);
        throw std::runtime_error("x");
    });
    self = &turnstile;
    EXPECT_THROW(turnstile.handle(Event::coin), std::runtime_error);
    EXPECT_EQ(&turnstile.state(), &unlocked());
    fail = false;
    turnstile.handle(Event::repair);  // the waiting push has been dropped
    EXPECT_EQ(&turnstile.state(), &unlocked());
}

}  // namespace
