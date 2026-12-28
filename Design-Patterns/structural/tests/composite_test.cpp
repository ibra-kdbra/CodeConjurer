#include "common/errors.hpp"
#include "structural/composite.hpp"
#include "structural/lessons.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <limits>
#include <random>
#include <stdexcept>

namespace {

using namespace patterns::composite;
using support::contains;
using support::message_of;
using Order = Stage::Order;

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "composite"});
    return support::run({patterns::structural_lessons()}, arguments);
}

std::unique_ptr<Stage> stage(const std::string& name, Order order = Order::in_turn) {
    return std::make_unique<Stage>(name, order);
}
std::unique_ptr<Task> task(const std::string& name, long long hours) { return std::make_unique<Task>(name, hours); }

TEST(CompositeTest, SceneOfTheReadme) {
    EXPECT_EQ(run({}).out,
              "moving house, in turn   11 h\n"
              "  pack, at once         5 h\n"
              "    books               3 h\n"
              "    kitchen             5 h\n"
              "  drive                 2 h\n"
              "  unpack                4 h\n"
              "work 14 h, duration 11 h\n");
}

TEST(CompositeTest, TasksAndStagesAreAskedInTheSameWay) {
    Stage house("house", Order::in_turn);
    Activity& walls = house.add(stage("walls", Order::at_once));
    walls.add(task("north", 7));
    walls.add(task("south", 9));
    house.add(task("roof", 20));
    const std::vector<std::pair<long long, long long>> expected = {{36, 29}, {16, 9}, {7, 7}, {9, 9}, {20, 20}};
    std::vector<std::pair<long long, long long>> found;
    std::string names;
    walk(house, [&](const Activity& activity, std::size_t depth) {
        found.emplace_back(activity.work(), activity.duration());
        names += std::to_string(depth) + activity.name() + ' ';
    });
    EXPECT_EQ(found, expected);
    EXPECT_EQ(names, "0house 1walls 2north 2south 1roof ");
    EXPECT_EQ(walls.stage(), &house);
    EXPECT_EQ(house.stage(), nullptr);
}

TEST(CompositeTest, WithoutSteps) {
    for (const Order order : {Order::in_turn, Order::at_once}) {
        const Stage empty("nothing", order);
        EXPECT_EQ(empty.work(), 0);
        EXPECT_EQ(empty.duration(), 0);
        EXPECT_TRUE(empty.steps().empty());
    }
    Task single("nap", 1);
    EXPECT_TRUE(single.steps().empty());
    EXPECT_EQ(message_of<std::logic_error>([&] { single.add(task("dream", 1)); }),
              "\"nap\" is a single task; it cannot have steps");
    EXPECT_EQ(message_of<std::logic_error>([&] { single.remove(single); }),
              "\"nap\" is a single task; it has no steps");
    EXPECT_EQ(Task("nothing to do", 0).work(), 0);
    EXPECT_THROW(Task("time machine", -1), std::invalid_argument);
}

TEST(CompositeTest, NothingContainsItself) {
    auto outer = stage("outer");
    auto& middle = dynamic_cast<Stage&>(outer->add(stage("middle")));
    Activity& inner = middle.add(stage("inner"));
    Stage* const itself = outer.get();
    std::unique_ptr<Activity> as_step = std::move(outer);
    for (Activity* place : {static_cast<Activity*>(itself), static_cast<Activity*>(&middle), &inner}) {
        EXPECT_EQ(message_of<std::invalid_argument>([&] { place->add(std::move(as_step)); }),
                  "\"outer\" cannot be a step of itself");
        ASSERT_NE(as_step, nullptr);  // it still belongs to the caller
    }
    EXPECT_THROW(inner.add(nullptr), std::invalid_argument);
    std::unique_ptr<Activity> childless = stage("childless");
    Activity& alone = *childless;
    EXPECT_THROW(alone.add(std::move(childless)), std::invalid_argument);
    EXPECT_NE(childless, nullptr);
}

/// Counts how many of its kind exist.
struct Counted : Task {
    explicit Counted(int& living) : Task("counted", 1), living_(&living) { ++living; }
    Counted(const Counted&) = delete;
    ~Counted() override { --*living_; }

private:
    int* living_;
};

TEST(CompositeTest, StepsBelongToTheirStage) {
    int living = 0;
    std::unique_ptr<Activity> removed;
    {
        Stage top("top", Order::in_turn);
        Activity& inner = top.add(stage("inner", Order::at_once));
        const Activity& first = inner.add(std::make_unique<Counted>(living));
        inner.add(std::make_unique<Counted>(living));
        top.add(std::make_unique<Counted>(living));
        EXPECT_EQ(living, 3);
        EXPECT_EQ(top.work(), 3);
        EXPECT_THROW(top.remove(first), std::invalid_argument);  // it is in another stage
        removed = inner.remove(first);
        EXPECT_EQ(removed->stage(), nullptr);
        EXPECT_EQ(top.work(), 2);
        EXPECT_THROW(inner.remove(*removed), std::invalid_argument);
    }
    EXPECT_EQ(living, 1);
    Stage other("other", Order::in_turn);
    other.add(std::move(removed));
    EXPECT_EQ(other.work(), 1);
    EXPECT_EQ(living, 1);
}

TEST(CompositeTest, ManyLevels) {
    for (const bool from_the_inside : {false, true}) {
        std::unique_ptr<Activity> top = stage("level");
        if (from_the_inside) {
            top->add(task("work", 3));
            for (int level = 1; level < 100'000; ++level) {
                auto outer = stage("level", level % 2 == 0 ? Order::in_turn : Order::at_once);
                outer->add(std::move(top));
                outer->add(task("more", 1));
                top = std::move(outer);
            }
            EXPECT_EQ(top->work(), 100'002);
            EXPECT_EQ(top->duration(), 3 + 49'999);
        } else {
            Activity* deepest = top.get();
            for (int level = 1; level < 100'000; ++level) deepest = &deepest->add(stage("level"));
            deepest->add(task("work", 3));
            EXPECT_EQ(top->work(), 3);
            EXPECT_EQ(top->duration(), 3);
        }
        std::size_t depth = 0;
        walk(*top, [&depth](const Activity&, std::size_t level) { depth = std::max(depth, level); });
        EXPECT_EQ(depth, 100'000U);
        top.reset();  // must not need a call for each level
    }
}

TEST(CompositeTest, SumsDoNotOverflow) {
    constexpr long long largest = std::numeric_limits<long long>::max();
    Stage at_once("at once", Order::at_once);
    at_once.add(task("a", largest));
    EXPECT_EQ(at_once.work(), largest);
    at_once.add(task("b", 1));
    EXPECT_EQ(at_once.duration(), largest);
    EXPECT_EQ(message_of<std::overflow_error>([&] { at_once.work(); }), "the hours of \"at once\" are too many");
    const auto result = run({"--plan", "a [b 9223372036854775807, c 1]"});
    EXPECT_EQ(result.status, 1);
    EXPECT_EQ(result.out, "");
    EXPECT_TRUE(contains(result.err, "too many"));
}

// The obvious calculation, for plans that are not deep.
long long simple_work(const Activity& activity) {
    long long sum = activity.steps().empty() ? activity.work() : 0;
    for (const auto& step : activity.steps()) sum += simple_work(*step);
    return sum;
}
long long simple_duration(const Activity& activity) {
    if (activity.steps().empty()) return activity.duration();
    const bool at_once = contains(activity.describe(), ", at once");
    long long result = 0;
    for (const auto& step : activity.steps()) {
        const long long hours = simple_duration(*step);
        result = at_once ? std::max(result, hours) : result + hours;
    }
    return result;
}

TEST(CompositeTest, RandomPlansComparedWithASimpleCalculation) {
    std::mt19937 random(6);
    for (int round = 0; round < 300; ++round) {
        Stage top("top", random() % 2 == 0 ? Order::in_turn : Order::at_once);
        std::vector<Activity*> stages = {&top};
        for (int i = 0; i < 40; ++i) {
            Activity& place = *stages[random() % stages.size()];
            if (random() % 3 == 0) {
                stages.push_back(&place.add(stage("s", random() % 2 == 0 ? Order::in_turn : Order::at_once)));
            } else {
                place.add(task("t", static_cast<long long>(random() % 20)));
            }
        }
        EXPECT_EQ(top.work(), simple_work(top));
        EXPECT_EQ(top.duration(), simple_duration(top));
        walk(top, [](const Activity& activity, std::size_t) { EXPECT_LE(activity.duration(), activity.work()); });
    }
}

TEST(CompositeTest, PlansAsText) {
    EXPECT_EQ(read_plan("nap 1")->describe(), "nap");
    EXPECT_EQ(read_plan("  phase 2   10  ")->name(), "phase 2");
    EXPECT_EQ(read_plan("phase 2 10")->work(), 10);
    EXPECT_EQ(read_plan("a[]")->work(), 0);
    EXPECT_EQ(read_plan("a { }")->describe(), "a, at once");
    EXPECT_EQ(read_plan("a[b{c 1,d 2},e 3]")->duration(), 5);
    EXPECT_EQ(read_plan("caf\xc3\xa9 2")->name(), "caf\xc3\xa9");
    EXPECT_EQ(read_plan(std::string(100, 'x') + " 1")->name().size(), 100U);

    const auto mistake = [](const std::string& plan) {
        return message_of<patterns::InputError>([&plan] { read_plan(plan); });
    };
    EXPECT_EQ(mistake(""), "position 1: a name is missing");
    EXPECT_EQ(mistake("a [b 1, ]"), "position 9: a name is missing");
    EXPECT_EQ(mistake("[b 1]"), "position 1: a name is missing");
    EXPECT_EQ(mistake("a [b]"), "position 4: \"b\" needs a name and its hours, or steps in [ ] or { }");
    EXPECT_EQ(mistake("a [3]"), "position 4: \"3\" needs a name and its hours, or steps in [ ] or { }");
    EXPECT_EQ(mistake("a [b -1]"), "position 4: \"b -1\" needs a name and its hours, or steps in [ ] or { }");
    EXPECT_EQ(mistake("a [b 1"), "position 7: expected , or ]");
    EXPECT_EQ(mistake("a {b 1]"), "position 7: expected , or }");
    EXPECT_EQ(mistake("a 1, b 2"), "position 4: there is something behind the plan");
    EXPECT_EQ(mistake("a [] b"), "position 6: there is something behind the plan");
    EXPECT_EQ(mistake("\xc3\xa9 [\xc3\xa9]"),
              "position 4: \"\xc3\xa9\" needs a name and its hours, or steps in [ ] or { }");
    EXPECT_EQ(mistake("a [b\n1]"), "position 5: a control character cannot be in a plan");
    EXPECT_EQ(mistake(std::string("a [] \0 b", 9)), "position 6: there is something behind the plan");
    EXPECT_EQ(mistake("a\xff 1"), "the plan is not valid UTF-8");
    EXPECT_EQ(mistake(std::string(101, 'x') + " 1"), "position 1: a name has at most 100 characters");
    EXPECT_EQ(mistake("a 9223372036854775808"),
              "position 1: \"a 9223372036854775808\" needs a name and its hours, or "
              "steps in [ ] or { }");
}

TEST(CompositeTest, TheDepthOfTextsIsLimited) {
    const auto nested = [](int levels) {
        std::string plan;
        for (int i = 0; i < levels; ++i) plan += "a[";
        return plan + std::string(static_cast<std::size_t>(levels), ']');
    };
    EXPECT_NO_THROW(read_plan(nested(100)));
    EXPECT_EQ(message_of<patterns::InputError>([&] { read_plan(nested(101)); }),
              "position 202: more than 100 stages inside each other");
    std::string behind_a_comma = "a[";
    for (int i = 0; i < 100; ++i) behind_a_comma += "1 1, a[";
    EXPECT_TRUE(contains(message_of<patterns::InputError>([&] { read_plan(behind_a_comma); }), "more than 100 stages"));
    EXPECT_EQ(run({"--plan", nested(100'000)}).status, 1);
    EXPECT_EQ(run({"--plan", nested(100)}).status, 0);
}

}  // namespace
