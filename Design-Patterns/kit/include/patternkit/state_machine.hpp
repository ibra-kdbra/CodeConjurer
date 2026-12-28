#pragma once

/// State as a building block: a table says which event leads from which state to which other one.

#include <algorithm>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace patternkit {

/// Thrown by StateMachine::handle() for a pair of state and event that the table does not contain.
struct MissingTransition : std::logic_error {
    using std::logic_error::logic_error;
};

/// The rules, separate from the machines that follow them, so that many machines can share one table.
/// Context: types of the objects that handle() passes on to the actions; may be left out.
template <class State, class Event, class... Context>
class TransitionTable {
public:
    using Action = std::function<void(Context&...)>;

    /// All states and all events. Throws std::invalid_argument if one appears twice.
    TransitionTable(std::vector<State> states, std::vector<Event> events)
        : states_(std::move(states)), events_(std::move(events)), rules_(states_.size() * events_.size()),
          entering_(states_.size()), leaving_(states_.size()) {
        check_unique(states_);
        check_unique(events_);
    }

    /// The event leads to `to`; the action runs on the way. If `to` is the same state, it is left and entered again.
    /// These functions throw std::invalid_argument for unknown states and events, and if the pair has a rule already.
    TransitionTable& on(const State& from, const Event& event, const State& to, Action action = {}) {
        return set(from, event, Rule{Kind::change, index(states_, to), std::move(action)});
    }

    /// The event changes nothing: the state is neither left nor entered, only the action runs.
    TransitionTable& stay(const State& in, const Event& event, Action action = {}) {
        return set(in, event, Rule{Kind::stay, index(states_, in), std::move(action)});
    }

    /// Runs whenever the state is entered or left. One action for each; a second one is a std::invalid_argument.
    TransitionTable& entering(const State& state, Action action) {
        return set(entering_[index(states_, state)], std::move(action));
    }
    TransitionTable& leaving(const State& state, Action action) {
        return set(leaving_[index(states_, state)], std::move(action));
    }

    /// The pairs without a rule. A test should check that there are none.
    std::vector<std::pair<State, Event>> gaps() const {
        std::vector<std::pair<State, Event>> result;
        for (std::size_t state = 0; state < states_.size(); ++state) {
            for (std::size_t event = 0; event < events_.size(); ++event) {
                if (rules_[state * events_.size() + event].kind == Kind::missing) {
                    result.emplace_back(states_[state], events_[event]);
                }
            }
        }
        return result;
    }

private:
    template <class S, class E, class... C>
    friend class StateMachine;

    enum class Kind { missing, stay, change };
    struct Rule {
        Kind kind = Kind::missing;
        std::size_t to = 0;
        Action action;
    };

    template <class Value>
    static std::size_t index(const std::vector<Value>& all, const Value& value) {
        const auto place = std::find(all.begin(), all.end(), value);
        if (place == all.end()) throw std::invalid_argument("this state or event is not in the table");
        return static_cast<std::size_t>(place - all.begin());
    }

    template <class Value>
    static void check_unique(const std::vector<Value>& all) {
        for (auto place = all.begin(); place != all.end(); ++place) {
            if (std::find(all.begin(), place, *place) != place) {
                throw std::invalid_argument("a state or event appears twice in the table");
            }
        }
    }

    TransitionTable& set(const State& state, const Event& event, Rule rule) {
        Rule& place = rules_[index(states_, state) * events_.size() + index(events_, event)];
        if (place.kind != Kind::missing) throw std::invalid_argument("this state and event have a rule already");
        place = std::move(rule);
        return *this;
    }

    TransitionTable& set(Action& place, Action action) {
        if (place) throw std::invalid_argument("this state has such an action already");
        place = std::move(action);
        return *this;
    }

    std::vector<State> states_;
    std::vector<Event> events_;
    std::vector<Rule> rules_;  // by number of the state, then of the event
    std::vector<Action> entering_;
    std::vector<Action> leaving_;
};

/// Follows a table. For one thread.
template <class State, class Event, class... Context>
class StateMachine {
public:
    using Table = TransitionTable<State, Event, Context...>;

    /// Throws std::invalid_argument for null or if the table does not know the first state, which is not "entered".
    StateMachine(std::shared_ptr<const Table> table, const State& first)
        : table_(std::move(table)), state_(number_of(table_, first)) {}
    StateMachine(Table table, const State& first)
        : StateMachine(std::make_shared<const Table>(std::move(table)), first) {}
    StateMachine(const StateMachine&) = delete;
    StateMachine& operator=(const StateMachine&) = delete;

    const State& state() const { return table_->states_[state_]; }

    /// Leaves the state, runs the action of the rule and enters the next state, in this order.
    ///
    /// An event that an action raises waits until this one is done; it gets the context of this call.
    /// Without a rule MissingTransition is thrown and nothing happens; an event that the table does not know is a
    /// std::invalid_argument. If an action throws, the exception goes to the caller and waiting events are dropped.
    /// The state is then the old one, unless the new one was being entered already.
    /// An action must not destroy the machine.
    void handle(const Event& event, Context&... context) {
        if (busy_) {
            waiting_.push_back(event);
            return;
        }
        busy_ = true;
        const Finish finish(*this);
        step(event, context...);
        while (!waiting_.empty()) {
            const Event next = std::move(waiting_.front());
            waiting_.pop_front();  // at once: if each event raises another one, the queue must not grow for ever
            step(next, context...);
        }
    }

private:
    struct Finish {
        explicit Finish(StateMachine& m) : machine(m) {}
        ~Finish() {
            machine.waiting_.clear();
            machine.busy_ = false;
        }
        Finish(const Finish&) = delete;
        Finish& operator=(const Finish&) = delete;
        StateMachine& machine;
    };

    static std::size_t number_of(const std::shared_ptr<const Table>& table, const State& state) {
        if (table == nullptr) throw std::invalid_argument("a state machine needs a table");
        return Table::index(table->states_, state);
    }

    void step(const Event& event, Context&... context) {
        const Table& table = *table_;
        const std::size_t number = Table::index(table.events_, event);
        const auto& rule = table.rules_[state_ * table.events_.size() + number];
        if (rule.kind == Table::Kind::missing) throw MissingTransition("the table has no rule for this state and event");
        const bool change = rule.kind == Table::Kind::change;
        if (change && table.leaving_[state_]) table.leaving_[state_](context...);
        if (rule.action) rule.action(context...);
        if (!change) return;
        state_ = rule.to;
        if (table.entering_[state_]) table.entering_[state_](context...);
    }

    std::shared_ptr<const Table> table_;
    std::size_t state_;
    std::deque<Event> waiting_;
    bool busy_ = false;
};

}  // namespace patternkit
