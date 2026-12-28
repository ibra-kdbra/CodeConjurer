#pragma once

#include "common/lesson.hpp"

#include <deque>
#include <functional>
#include <string>
#include <vector>

/// State: a turnstile that reacts to the same event differently, depending on its state.
namespace patterns::state {

enum class Event { coin, push, failure, repair };

/// Throws InputError with the known events for any other text.
Event event_named(const std::string& name);

class State;

/// What a state answers: the state that follows, and what happens on the way.
struct Reaction {
    const State& next;
    std::string remark;
};

/// Role: state. The states have no data of their own, so one object of each is enough for all turnstiles.
class State {
public:
    virtual ~State() = default;
    virtual std::string name() const = 0;
    /// One function for each event. A new state that forgets one does not compile.
    virtual Reaction coin() const = 0;
    virtual Reaction push() const = 0;
    virtual Reaction failure() const = 0;
    virtual Reaction repair() const = 0;
};

/// Roles: concrete states.
const State& locked();
const State& unlocked();
const State& out_of_order();

/// Role: context. Passes each event on to its present state.
class Turnstile {
public:
    /// Called after each event with the state before, the one after and the remark.
    using Listener = std::function<void(const State& before, const State& after, const std::string& remark)>;

    explicit Turnstile(Listener listener = {}) : listener_(std::move(listener)) {}

    const State& state() const { return *state_; }
    /// An event that arrives while another one is being handled (from the listener) waits until that is done.
    /// If the listener throws, the waiting events are dropped and the state remains the new one.
    void handle(Event event);

private:
    const State* state_ = &locked();
    Listener listener_;
    std::deque<Event> waiting_;
    bool busy_ = false;
};

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::state
