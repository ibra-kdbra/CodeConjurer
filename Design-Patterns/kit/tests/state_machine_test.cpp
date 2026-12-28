#include <patternkit/state_machine.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <string>

namespace {

using patternkit::MissingTransition;
using patternkit::StateMachine;
using patternkit::TransitionTable;

enum class Door { closed, open, locked };
enum class Event { push, pull, turn };

using Table = TransitionTable<Door, Event, std::string>;
using Machine = StateMachine<Door, Event, std::string>;

Table::Action note(const char* text) {
    return [text](std::string& log) { log += text; };
}

Table door() {
    Table table({Door::closed, Door::open, Door::locked}, {Event::push, Event::pull, Event::turn});
    table.on(Door::closed, Event::push, Door::open, note("push "))
        .on(Door::open, Event::pull, Door::closed)
        .on(Door::closed, Event::turn, Door::locked)
        .on(Door::locked, Event::turn, Door::closed)
        .stay(Door::locked, Event::push, note("rattle "))
        .on(Door::open, Event::push, Door::open, note("again "))
        .entering(Door::open, note("+open "))
        .leaving(Door::open, note("-open "))
        .entering(Door::locked, note("+locked "))
        .leaving(Door::locked, note("-locked "));
    return table;
}

TEST(StateMachineTest, FollowsTheTable) {
    std::string log;
    Machine machine(door(), Door::closed);
    machine.handle(Event::push, log);
    EXPECT_EQ(machine.state(), Door::open);
    EXPECT_EQ(log, "push +open ");
    log.clear();
    machine.handle(Event::push, log);  // to the same state: left and entered again
    EXPECT_EQ(log, "-open again +open ");
    log.clear();
    machine.handle(Event::pull, log);
    machine.handle(Event::turn, log);
    machine.handle(Event::push, log);  // stays
    EXPECT_EQ(log, "-open +locked rattle ");
    EXPECT_EQ(machine.state(), Door::locked);
}

TEST(StateMachineTest, FindsGaps) {
    Table table = door();
    const std::vector<std::pair<Door, Event>> gaps = {
        {Door::closed, Event::pull}, {Door::open, Event::turn}, {Door::locked, Event::pull}};
    EXPECT_EQ(table.gaps(), gaps);
    std::string log;
    Machine machine(table, Door::closed);
    EXPECT_THROW(machine.handle(Event::pull, log), MissingTransition);
    EXPECT_EQ(machine.state(), Door::closed);
    machine.handle(Event::push, log);  // it goes on
    for (const auto& [state, event] : gaps) table.stay(state, event);
    EXPECT_TRUE(table.gaps().empty());
}

TEST(StateMachineTest, WrongTablesAreRefused) {
    EXPECT_THROW(Table({Door::open, Door::open}, {}), std::invalid_argument);
    EXPECT_THROW(Table({}, {Event::push, Event::pull, Event::push}), std::invalid_argument);
    Table table({Door::open, Door::closed}, {Event::push});
    EXPECT_THROW(table.on(Door::locked, Event::push, Door::open), std::invalid_argument);
    EXPECT_THROW(table.on(Door::open, Event::pull, Door::open), std::invalid_argument);
    EXPECT_THROW(table.on(Door::open, Event::push, Door::locked), std::invalid_argument);
    EXPECT_THROW(table.entering(Door::locked, note("")), std::invalid_argument);
    table.on(Door::open, Event::push, Door::closed);
    EXPECT_THROW(table.on(Door::open, Event::push, Door::open), std::invalid_argument);
    EXPECT_THROW(table.stay(Door::open, Event::push), std::invalid_argument);
    table.entering(Door::open, note("")).leaving(Door::open, note(""));
    EXPECT_THROW(table.entering(Door::open, note("")), std::invalid_argument);
    EXPECT_THROW(table.leaving(Door::open, note("")), std::invalid_argument);

    EXPECT_THROW(Machine(table, Door::locked), std::invalid_argument);
    EXPECT_THROW(Machine(nullptr, Door::open), std::invalid_argument);
    std::string log;
    EXPECT_THROW(Machine(table, Door::open).handle(Event::pull, log), std::invalid_argument);
}

TEST(StateMachineTest, EventsFromActionsWait) {
    Machine* self = nullptr;
    Table table({Door::closed, Door::open, Door::locked}, {Event::push, Event::pull, Event::turn});
    table
        .on(Door::closed, Event::push, Door::open,
            [&self](std::string& log) {
                self->handle(Event::pull, log);
                self->handle(Event::turn, log);
                log += "push ";
            })
        .on(Door::open, Event::pull, Door::closed, note("pull "))
        .on(Door::closed, Event::turn, Door::locked, note("turn "));
    Machine machine(table, Door::closed);
    self = &machine;
    std::string log;
    machine.handle(Event::push, log);
    EXPECT_EQ(log, "push pull turn ");
    EXPECT_EQ(machine.state(), Door::locked);
}

struct CountedEvent {
    static int alive;
    static int most;
    int number;
    explicit CountedEvent(int number_) : number(number_) { count(); }
    CountedEvent(const CountedEvent& other) : number(other.number) { count(); }
    CountedEvent& operator=(const CountedEvent&) = default;
    ~CountedEvent() { --alive; }
    static void count() { most = std::max(most, ++alive); }
    friend bool operator==(const CountedEvent& a, const CountedEvent& b) { return a.number == b.number; }
};
int CountedEvent::alive = 0;
int CountedEvent::most = 0;

TEST(StateMachineTest, EventsThatAreDoneAreNotKept) {
    // Two chains of events, each of which raises the next one: the queue is never empty, but must not grow.
    StateMachine<int, CountedEvent>* self = nullptr;
    int rounds = 0;
    TransitionTable<int, CountedEvent> table({0}, {CountedEvent(0), CountedEvent(1), CountedEvent(2)});
    table.stay(0, CountedEvent(0), [&self] {
        self->handle(CountedEvent(1));
        self->handle(CountedEvent(2));
    });
    for (const int number : {1, 2}) {
        table.stay(0, CountedEvent(number), [&self, &rounds, number] {
            if (++rounds < 1000) self->handle(CountedEvent(number));
        });
    }
    StateMachine<int, CountedEvent> machine(table, 0);
    self = &machine;
    CountedEvent::most = 0;
    machine.handle(CountedEvent(0));
    EXPECT_GE(rounds, 1000);
    EXPECT_LT(CountedEvent::most, 50);
}

TEST(StateMachineTest, FailingActions) {
    std::string failing;
    Machine* self = nullptr;
    const auto fails_as = [&](const char* name) {
        return [&failing, &self, name](std::string& log) {
            log += name;
            if (failing != name) return;
            self->handle(Event::pull, log);  // waits, and is dropped
            throw std::runtime_error(name);
        };
    };
    Table table({Door::closed, Door::open}, {Event::push, Event::pull});
    table.leaving(Door::closed, fails_as("leave"))
        .entering(Door::open, fails_as("enter"))
        .on(Door::closed, Event::push, Door::open, fails_as("act"))
        .on(Door::open, Event::pull, Door::closed);
    const auto run = [&](const char* step) {
        failing = step;
        std::string log;
        Machine machine(table, Door::closed);
        self = &machine;
        EXPECT_THROW(machine.handle(Event::push, log), std::runtime_error);
        const Door after = machine.state();
        failing.clear();
        if (after == Door::closed) machine.handle(Event::push, log);
        EXPECT_EQ(machine.state(), Door::open);
        return after;
    };
    EXPECT_EQ(run("leave"), Door::closed);
    EXPECT_EQ(run("act"), Door::closed);
    EXPECT_EQ(run("enter"), Door::open);  // the new state was being entered already
}

TEST(StateMachineTest, MachinesShareATable) {
    const auto table = std::make_shared<const Table>(door());
    std::string log;
    Machine one(table, Door::closed);
    Machine two(table, Door::closed);
    one.handle(Event::turn, log);
    EXPECT_EQ(one.state(), Door::locked);
    EXPECT_EQ(two.state(), Door::closed);
}

TEST(StateMachineTest, StatesMayBeTextsAndNeedNoContext) {
    TransitionTable<std::string, char> table({"start", "end"}, {'x'});
    int calls = 0;
    table.on("start", 'x', "end", [&calls] { ++calls; });
    StateMachine<std::string, char> machine(table, "start");
    machine.handle('x');
    EXPECT_EQ(machine.state(), "end");
    EXPECT_EQ(calls, 1);
}

}  // namespace
