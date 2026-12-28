#include "behavioral/lessons.hpp"
#include "behavioral/mediator.hpp"
#include "common/text.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <sstream>

namespace {

using namespace patterns::mediator;
using support::contains;
using support::message_of;

/// The house of the scene.
struct MediatorTest : testing::Test {
    MediatorTest() {
        house.add("oven", 2500, false);
        house.add("kettle", 2000, false);
        house.add("car", 3500, true);
        house.add("boiler", 2000, true);
    }

    void turn(const std::string& name, bool on) { house.find(name).turn(on); }

    /// "oven car": who runs at the moment.
    std::string running() const {
        std::string names;
        for (const auto& appliance : house.appliances()) {
            if (appliance->is_running()) names += (names.empty() ? "" : " ") + appliance->name();
        }
        return names;
    }

    House house{6000};
};

TEST_F(MediatorTest, WhoCanWaitMakesRoomAndComesBack) {
    turn("car", true);
    turn("boiler", true);
    EXPECT_EQ(running(), "car boiler");
    EXPECT_EQ(house.used(), 5500);
    turn("oven", true);
    EXPECT_EQ(running(), "oven car");  // exactly the limit; the boiler was switched on after the car
    EXPECT_EQ(house.used(), 6000);
    turn("kettle", true);
    EXPECT_EQ(running(), "oven kettle");
    EXPECT_TRUE(house.find("car").is_on());
    turn("kettle", false);
    EXPECT_EQ(running(), "oven car");
    turn("oven", false);
    EXPECT_EQ(running(), "car boiler");
}

TEST_F(MediatorTest, WhoCannotWaitIsNotInterrupted) {
    house.add("sauna", 4500, false);
    turn("oven", true);
    turn("sauna", true);  // too much together
    EXPECT_EQ(running(), "oven");
    turn("kettle", true);  // came after the sauna, but fits
    EXPECT_EQ(running(), "oven kettle");
    turn("oven", false);  // the sauna has waited longer, but the kettle keeps what it has
    EXPECT_EQ(running(), "kettle");
    turn("kettle", false);
    EXPECT_EQ(running(), "sauna");
}

TEST_F(MediatorTest, TheOrderOfSwitchingOnCounts) {
    House small(3500);
    Appliance& boiler = small.add("boiler", 2000, true);
    Appliance& car = small.add("car", 3500, true);
    car.turn(true);
    boiler.turn(true);
    EXPECT_TRUE(car.is_running());
    EXPECT_FALSE(boiler.is_running());
    car.turn(false);
    EXPECT_TRUE(boiler.is_running());
    car.turn(true);  // at the end of the queue now
    EXPECT_FALSE(car.is_running());
}

TEST_F(MediatorTest, WhatTheMediatorDoesIsNotReportedBack) {
    turn("car", true);
    turn("oven", true);
    EXPECT_EQ(house.reports(), 2);
    turn("kettle", true);  // stops the car
    EXPECT_EQ(running(), "oven kettle");
    EXPECT_EQ(house.reports(), 3);
    turn("kettle", true);  // the switch stands there already
    EXPECT_EQ(house.reports(), 3);
}

TEST_F(MediatorTest, ARemovedApplianceIsNotUsedAnyMore) {
    for (const char* name : {"oven", "car", "kettle"}) turn(name, true);
    EXPECT_EQ(running(), "oven kettle");
    house.remove("oven");
    EXPECT_EQ(running(), "kettle car");  // its power goes to the car
    house.remove("car");
    turn("kettle", false);
    turn("kettle", true);
    EXPECT_EQ(running(), "kettle");
    EXPECT_THROW(house.find("car"), std::out_of_range);
    EXPECT_THROW(house.remove("car"), std::out_of_range);
    house.remove("boiler");  // was never switched on
    EXPECT_EQ(house.appliances().size(), 1U);
}

TEST_F(MediatorTest, WhatCannotBeAdded) {
    EXPECT_EQ(message_of<std::invalid_argument>([&] { house.add("sauna", 6001, true); }),
              "the sauna needs 6001 W, but the connection has 6000 W");
    EXPECT_THROW(house.add("lamp", 0, false), std::invalid_argument);
    EXPECT_THROW(house.add("oven", 100, false), std::invalid_argument);
    EXPECT_EQ(house.appliances().size(), 4U);
    house.add("sauna", 6000, true).turn(true);
    EXPECT_EQ(running(), "sauna");
}

/// Nobody is started before the others have stopped, so the limit holds at every moment.
TEST_F(MediatorTest, StopsBeforeItStarts) {
    turn("car", true);
    turn("boiler", true);
    std::ostringstream out;
    {
        const patterns::trace::Recording recording(out);
        turn("oven", true);
        turn("kettle", true);
    }
    const std::string trace = out.str();
    EXPECT_LT(trace.find("the boiler stops"), trace.find("the oven runs")) << trace;
    EXPECT_LT(trace.find("the car stops"), trace.find("the kettle runs")) << trace;
    EXPECT_TRUE(contains(trace, "the house lets the car wait")) << trace;
}

/// The rules as they stand in the header, checked after each of many random actions.
TEST_F(MediatorTest, TheRulesHoldForRandomActions) {
    std::mt19937 random(17);
    for (int round = 0; round < 100; ++round) {
        House any(1000);
        std::vector<Appliance*> all;
        for (int i = 0; i < 6; ++i) {
            all.push_back(&any.add(std::string(1, static_cast<char>('a' + i)), 100 + static_cast<int>(random() % 700),
                                   random() % 2 == 0));
        }
        std::vector<Appliance*> queue;
        for (int step = 0; step < 50; ++step) {
            Appliance& chosen = *all[random() % all.size()];
            std::vector<const Appliance*> kept;  // those that must not be interrupted
            for (const Appliance* one : all) {
                if (one != &chosen && one->is_running() && !one->can_wait()) kept.push_back(one);
            }
            queue.erase(std::remove(queue.begin(), queue.end(), &chosen), queue.end());
            if (!chosen.is_on()) queue.push_back(&chosen);
            chosen.turn(!chosen.is_on());

            ASSERT_LE(any.used(), any.limit());
            for (const Appliance* one : kept) ASSERT_TRUE(one->is_running());
            for (const Appliance* one : all) ASSERT_TRUE(one->is_on() || !one->is_running());
            // Whoever waits would not fit beside those that come before it.
            for (std::size_t i = 0; i < queue.size(); ++i) {
                if (queue[i]->is_running()) continue;
                int before = queue[i]->watts();
                for (std::size_t j = 0; j < queue.size(); ++j) {
                    const bool earlier =
                        queue[i]->can_wait()
                            ? !queue[j]->can_wait() || j < i
                            : !queue[j]->can_wait() && (j < i || std::count(kept.begin(), kept.end(), queue[j]));
                    if (earlier && queue[j]->is_running()) before += queue[j]->watts();
                }
                ASSERT_GT(before, any.limit());
            }
        }
    }
}

TEST_F(MediatorTest, OptionsOfTheScene) {
    const auto run = [](const std::vector<std::string>& options) {
        std::vector<std::string> arguments = {"run", "mediator"};
        arguments.insert(arguments.end(), options.begin(), options.end());
        return support::run({patterns::behavioral_lessons()}, arguments);
    };
    EXPECT_TRUE(contains(run({"--switch", " oven on , car on"}).out,
                         "\noven on       2500  runs    -       -       -\n"
                         "car on        6000  runs    -       runs    -\n"));
    EXPECT_TRUE(contains(run({"--limit", "5999", "--switch", "oven on,car on"}).out,
                         "\ncar on        2500  runs    -       waits   -\n"));
    const auto unknown = run({"--switch", "oven on,fan on"});
    EXPECT_EQ(unknown.status, 1);
    EXPECT_EQ(unknown.out, "");
    EXPECT_EQ(unknown.err, "patterns: action 2: there is no \"fan\" in the house\n");
    for (const char* wrong : {"", "oven", "on", "oven  on x", "oven on,", "oven ON"}) {
        EXPECT_EQ(run({"--switch", wrong}).status, 1) << wrong;
    }
    EXPECT_EQ(run({"--limit", "3499"}).status, 2);
}

}  // namespace
