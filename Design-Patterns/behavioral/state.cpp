#include "state.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <ostream>

namespace patterns::state {

namespace {

class Locked : public State {
    std::string name() const override { return "locked"; }
    Reaction coin() const override { return {unlocked(), "the arm is released"}; }
    Reaction push() const override { return {*this, "the bell rings"}; }
    Reaction failure() const override { return {out_of_order(), "the light goes out"}; }
    Reaction repair() const override { return {*this, "there is nothing to repair"}; }
};

class Unlocked : public State {
    std::string name() const override { return "unlocked"; }
    Reaction coin() const override { return {*this, "the coin comes back"}; }
    Reaction push() const override { return {locked(), "one person passes"}; }
    Reaction failure() const override { return {out_of_order(), "the light goes out"}; }
    Reaction repair() const override { return {*this, "there is nothing to repair"}; }
};

class OutOfOrder : public State {
    std::string name() const override { return "out of order"; }
    Reaction coin() const override { return {*this, "the coin comes back"}; }
    Reaction push() const override { return {*this, "the arm does not move"}; }
    Reaction failure() const override { return {*this, "it is broken already"}; }
    Reaction repair() const override { return {locked(), "the light is on again"}; }
};

}  // namespace

const State& locked() {
    static const Locked state;
    return state;
}
const State& unlocked() {
    static const Unlocked state;
    return state;
}
const State& out_of_order() {
    static const OutOfOrder state;
    return state;
}

Event event_named(const std::string& name) {
    if (name == "coin") return Event::coin;
    if (name == "push") return Event::push;
    if (name == "failure") return Event::failure;
    if (name == "repair") return Event::repair;
    throw InputError("unknown event " + text::quoted(name) + "; known are coin, push, failure, repair");
}

void Turnstile::handle(Event event) {
    waiting_.push_back(event);
    if (busy_) return;
    busy_ = true;
    try {
        while (!waiting_.empty()) {
            const Event next = waiting_.front();
            waiting_.pop_front();
            const State& before = *state_;
            trace::say("the turnstile asks its state \"", before.name(), "\"");
            // No default: the compiler warns if a new event is forgotten here.
            const Reaction reaction = [&] {
                switch (next) {
                    case Event::coin: return before.coin();
                    case Event::push: return before.push();
                    case Event::failure: return before.failure();
                    case Event::repair: break;
                }
                return before.repair();
            }();
            state_ = &reaction.next;
            if (listener_) listener_(before, reaction.next, reaction.remark);
        }
    } catch (...) {
        waiting_.clear();
        busy_ = false;
        throw;
    }
    busy_ = false;
}

std::vector<Option> options() {
    return {Option::text("events", "LIST", "events with commas between them: coin, push, failure, repair")
                .with_default("push,coin,push,coin,coin,failure,push,repair")};
}

void run(const Options& options, Console& console) {
    std::vector<Event> events;  // all of them are read first: a typing mistake at the end should not half run
    const std::vector<std::string> names = text::split(options.text("events"), ',');
    for (const std::string& name : names) events.push_back(event_named(name));

    std::size_t number = 0;
    Turnstile turnstile([&](const State& before, const State& after, const std::string& remark) {
        console.out << text::padded(names[number], 9);
        if (&before == &after) {
            console.out << "stays " << after.name();
        } else {
            console.out << before.name() << " -> " << after.name();
        }
        console.out << ": " << remark << '\n';
    });
    console.out << "start: " << turnstile.state().name() << '\n';
    for (const Event event : events) {
        turnstile.handle(event);
        ++number;
    }
}

}  // namespace patterns::state
