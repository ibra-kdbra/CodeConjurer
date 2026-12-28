#pragma once

#include "common/lesson.hpp"
#include "common/trace.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

/// Composite: a plan of work, in which a stage consists of tasks and other stages.
namespace patterns::composite {

class Stage;

/// Role: component. What can be asked of a task as well as of a stage.
class Activity {
public:
    explicit Activity(std::string name) : name_(std::move(name)), life_("the activity " + name_) {}
    virtual ~Activity() = default;
    Activity(const Activity&) = delete;
    Activity& operator=(const Activity&) = delete;

    const std::string& name() const { return name_; }
    const Stage* stage() const { return stage_; }  ///< the stage it belongs to; null at the top

    /// In hours. Work is what all people together have to do, duration is how long it takes; steps that are done at
    /// once shorten only the duration. Both throw std::overflow_error instead of returning a wrong sum.
    long long work() const;
    long long duration() const;

    virtual std::string describe() const = 0;  ///< the name, and what is special
    /// What it consists of; nothing for a task.
    virtual const std::vector<std::unique_ptr<Activity>>& steps() const;
    /// Takes the step over and returns it. A task throws std::logic_error, a step that contains this stage is a
    /// std::invalid_argument. After an exception `step` still belongs to the caller.
    virtual Activity& add(std::unique_ptr<Activity>&& step);
    /// Gives one of the steps back. Throws std::invalid_argument if it is not directly in here.
    virtual std::unique_ptr<Activity> remove(const Activity& step);

private:
    friend class Stage;
    virtual Stage* as_stage() { return nullptr; }
    virtual long long own_hours() const { return 0; }
    virtual bool at_once() const { return false; }
    long long hours(bool only_duration) const;

    std::string name_;
    Stage* stage_ = nullptr;
    trace::Life life_;
};

/// Role: leaf.
class Task : public Activity {
public:
    Task(std::string name, long long hours);  ///< throws std::invalid_argument for negative hours
    std::string describe() const override { return name(); }

private:
    long long own_hours() const override { return hours_; }

    long long hours_;
};

/// Role: composite. Owns its steps.
class Stage : public Activity {
public:
    enum class Order { in_turn, at_once };

    Stage(std::string name, Order order) : Activity(std::move(name)), order_(order) {}
    ~Stage() override;

    std::string describe() const override;
    const std::vector<std::unique_ptr<Activity>>& steps() const override { return steps_; }
    Activity& add(std::unique_ptr<Activity>&& step) override;
    std::unique_ptr<Activity> remove(const Activity& step) override;

private:
    Stage* as_stage() override { return this; }
    bool at_once() const override { return order_ == Order::at_once; }

    Order order_;
    std::vector<std::unique_ptr<Activity>> steps_;
};

/// Calls the action for `top` and everything in it, each stage before its steps, with the depth (0 for `top`).
/// No function calls itself for that, so the depth of a plan is only limited by the memory.
void walk(const Activity& top, const std::function<void(const Activity& activity, std::size_t depth)>& action);

/// Reads a plan such as "moving house [pack {books 3, kitchen 5}, drive 2]": a task is a name with its hours, a stage
/// is a name with its steps, in [ ] if they are done in turn and in { } if they are done at once. A name has 1 to 100
/// characters; stages can be nested 100 deep. Throws InputError with the position of the mistake, counted from 1.
std::unique_ptr<Activity> read_plan(const std::string& text);

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::composite
