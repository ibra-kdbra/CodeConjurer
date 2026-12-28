#pragma once

#include "common/lesson.hpp"

#include <cstddef>
#include <iosfwd>
#include <list>
#include <memory>
#include <string>
#include <vector>

/// Command: the changes of a seating plan are objects, so that they can be combined, taken back and done again.
namespace patterns::command {

/// Role: receiver. Seats with the numbers 1 to size() and the guests on them. Knows nothing about commands.
class SeatingPlan {
public:
    explicit SeatingPlan(std::size_t seats) : guests_(seats) {}

    std::size_t size() const { return guests_.size(); }
    /// An empty text if the seat is free. Throws std::out_of_range for a seat that does not exist.
    const std::string& guest(std::size_t seat) const;

    // These functions throw a std::logic_error and then have changed nothing.

    /// The seat has to be free, and the guest must not sit anywhere yet.
    void take(std::size_t seat, std::string guest);
    /// Returns who sat there. Somebody has to.
    std::string leave(std::size_t seat);
    /// One of the seats or both may be free.
    void swap(std::size_t seat, std::size_t other);

private:
    std::vector<std::string> guests_;
};

/// Role: command. A change that has not necessarily happened yet, and that knows how to take itself back.
class Command {
public:
    virtual ~Command() = default;
    /// Does all of the change, or throws and leaves the plan as it was.
    virtual void execute(SeatingPlan& plan) = 0;
    /// Only possible if the plan is in the state that execute() left behind; then it cannot fail.
    virtual void undo(SeatingPlan& plan) = 0;
};

using CommandPtr = std::unique_ptr<Command>;

/// Role: concrete command.
class Seat : public Command {
public:
    Seat(std::size_t seat, std::string guest) : seat_(seat), guest_(std::move(guest)) {}
    void execute(SeatingPlan& plan) override { plan.take(seat_, guest_); }
    void undo(SeatingPlan& plan) override { plan.leave(seat_); }

private:
    std::size_t seat_;
    std::string guest_;
};

/// Role: concrete command. Has to remember who sat there; nobody else would know it when the change is taken back.
class Free : public Command {
public:
    explicit Free(std::size_t seat) : seat_(seat) {}
    void execute(SeatingPlan& plan) override { guest_ = plan.leave(seat_); }
    void undo(SeatingPlan& plan) override { plan.take(seat_, std::move(guest_)); }

private:
    std::size_t seat_;
    std::string guest_;
};

/// Role: concrete command. Swapping the same seats again takes it back.
class Swap : public Command {
public:
    Swap(std::size_t seat, std::size_t other) : seat_(seat), other_(other) {}
    void execute(SeatingPlan& plan) override { plan.swap(seat_, other_); }
    void undo(SeatingPlan& plan) override { plan.swap(seat_, other_); }

private:
    std::size_t seat_;
    std::size_t other_;
};

/// Role: macro command. A party is seated as a whole or not at all: several commands that are one step from outside.
class Party : public Command {
public:
    void add(CommandPtr command);  ///< throws std::invalid_argument for null
    void execute(SeatingPlan& plan) override;
    void undo(SeatingPlan& plan) override;

private:
    void undo_first(std::size_t count, SeatingPlan& plan);

    std::vector<CommandPtr> commands_;
};

/// Role: invoker. Has commands executed without knowing what they do, and keeps them for later.
class Planner {
public:
    explicit Planner(std::size_t seats) : plan_(seats), next_(steps_.end()) {}
    Planner(const Planner&) = delete;
    Planner& operator=(const Planner&) = delete;

    const SeatingPlan& plan() const { return plan_; }

    /// If the command throws, plan and steps stay as they were. Otherwise everything that could be done again is
    /// forgotten.
    void execute(CommandPtr command);
    bool undo();  ///< false if there is nothing to take back
    bool redo();  ///< false if there is nothing to do again

private:
    SeatingPlan plan_;
    std::list<CommandPtr> steps_;
    std::list<CommandPtr>::iterator next_;  // what redo() would execute; everything in front of it has happened
};

/// Runs a script with one command in each line. Throws InputError with the number of the line.
/// With `echo` each line is printed before it is executed.
void run_script(std::istream& script, Planner& planner, std::ostream& out, bool echo);

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::command
