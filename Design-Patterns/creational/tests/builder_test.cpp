#include "common/errors.hpp"
#include "creational/builder.hpp"
#include "creational/lessons.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <random>
#include <stdexcept>

namespace {

using namespace patterns::builder;
using support::contains;
using support::message_of;

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "builder"});
    return support::run({patterns::creational_lessons()}, arguments);
}

std::string sheet_for(const std::string& steps) {
    BrakeSheetBuilder builder;
    Yardmaster(read_steps(steps)).put_together(builder);
    return builder.sheet().text();
}

TEST(BuilderTest, TheSameStepsGiveATrainAndItsBrakeSheet) {
    const Yardmaster yardmaster(read_steps("engine, wagon 12, wagon 66, wagon"));
    RealTrainBuilder real;
    yardmaster.put_together(real);
    EXPECT_EQ(real.take_train().drawing(), patterns::train::example_train().drawing());
    BrakeSheetBuilder paper;
    yardmaster.put_together(paper);
    EXPECT_EQ(paper.sheet().text(), "76 m, 196 t, 16 axles, heaviest axle 21.0 t in wagon 2");
    EXPECT_EQ(run({}).out, patterns::train::example_train().drawing() + paper.sheet().text() + '\n');
}

TEST(BuilderTest, BrakeSheets) {
    EXPECT_EQ(sheet_for("engine"), "19 m, 64 t, 4 axles, heaviest axle 16.0 t in the engine");
    EXPECT_EQ(sheet_for("engine, wagon 46"),
              "38 m, 128 t, 8 axles, heaviest axle 16.0 t in the engine");  // equal: the first
    EXPECT_EQ(sheet_for("engine, wagon 47, wagon 47"), "57 m, 194 t, 12 axles, heaviest axle 16.3 t in wagon 1");
    EXPECT_EQ(sheet_for(""), "0 m, 0 t, 0 axles");
    EXPECT_EQ((BrakeSheet{3, 2, 1, 2.0, 0}.text()), "3 m, 2 t, 1 axle, heaviest axle 2.0 t in the engine");
}

TEST(BuilderTest, ASecondBuildingStartsAtZero) {
    BrakeSheetBuilder paper;
    RealTrainBuilder real;
    for (const std::string steps : {"engine, wagon 66, wagon 66", "engine, wagon 12, wagon 66, wagon"}) {
        Yardmaster(read_steps(steps)).put_together(paper);
        Yardmaster(read_steps(steps)).put_together(real);
    }
    EXPECT_EQ(paper.sheet().text(), "76 m, 196 t, 16 axles, heaviest axle 21.0 t in wagon 2");
    EXPECT_EQ(real.take_train().size(), 4U);
}

TEST(BuilderTest, NothingWorksBeforeTheStart) {
    BrakeSheetBuilder paper;
    EXPECT_THROW(paper.sheet(), std::logic_error);
    RealTrainBuilder real;
    EXPECT_THROW(real.take_train(), std::logic_error);
    for (TrainBuilder* builder : std::initializer_list<TrainBuilder*>{&paper, &real}) {
        const std::string message = "the building of a train has not been started";
        EXPECT_EQ(message_of<std::logic_error>([&] { builder->add_engine(); }), message);
        EXPECT_EQ(message_of<std::logic_error>([&] { builder->add_wagon(1); }), message);
        builder->start();
        builder->add_engine();
    }
    EXPECT_EQ(real.take_train().size(), 1U);
    EXPECT_THROW(real.take_train(), std::logic_error);  // it has been handed over
    EXPECT_THROW(real.add_wagon(1), std::logic_error);
    EXPECT_EQ(paper.sheet().axles, 4);
    EXPECT_EQ(paper.sheet().axles, 4);  // a sheet can be read twice
}

TEST(BuilderTest, BothRefuseTheSameStepsWithTheSameWords) {
    BrakeSheetBuilder paper;
    RealTrainBuilder real;
    for (TrainBuilder* builder : std::initializer_list<TrainBuilder*>{&paper, &real}) {
        const auto refusal = [&](const std::string& steps) {
            return message_of<std::invalid_argument>([&] { Yardmaster(read_steps(steps)).put_together(*builder); });
        };
        EXPECT_EQ(refusal("wagon, engine"), "vehicle 0 has to be an engine, not a wagon");
        EXPECT_EQ(refusal("engine, wagon, engine"), "vehicle 2 cannot be an engine: the train has one already");
        EXPECT_EQ(refusal("engine, wagon 67"), "vehicle 1 has a load of 67 t; 0 to 66 t are allowed for this wagon");
        builder->start();
        builder->add_engine();
        EXPECT_THROW(builder->add_wagon(-1), std::invalid_argument);
        for (int i = 0; i < 999; ++i) builder->add_wagon(0);
        EXPECT_EQ(message_of<std::invalid_argument>([&] { builder->add_wagon(0); }),
                  "vehicle 1000 is too many: a train has at most 999 wagons");
    }
    EXPECT_EQ(paper.sheet().axles, 4000);  // refused steps have left no trace
    EXPECT_EQ(real.take_train().size(), 1000U);
}

TEST(BuilderTest, TheSheetAgreesWithTheTrain) {
    std::mt19937 random(23);
    for (int round = 0; round < 300; ++round) {
        std::vector<Step> steps = {{Step::Kind::engine}};
        for (std::size_t wagons = random() % 40; steps.size() <= wagons;) {
            steps.push_back({Step::Kind::wagon, static_cast<int>(random() % 67)});
        }
        BrakeSheetBuilder paper;
        RealTrainBuilder real;
        Yardmaster(steps).put_together(paper);
        Yardmaster(steps).put_together(real);
        const Train train = real.take_train();
        const BrakeSheet& sheet = paper.sheet();
        EXPECT_EQ(sheet.length, train.length());
        EXPECT_EQ(sheet.mass, train.mass());
        int axles = 0;
        const auto per_axle = [&](std::size_t number) {
            return static_cast<double>(train.vehicle(number).mass()) / train.vehicle(number).model().axles;
        };
        for (std::size_t number = 0; number < train.size(); ++number) {
            axles += train.vehicle(number).model().axles;
            EXPECT_LE(per_axle(number), sheet.heaviest_axle);
            if (number < sheet.heaviest_vehicle) {
                EXPECT_LT(per_axle(number), sheet.heaviest_axle);
            }
        }
        EXPECT_EQ(sheet.axles, axles);
        EXPECT_EQ(per_axle(sheet.heaviest_vehicle), sheet.heaviest_axle);
    }
}

TEST(BuilderTest, StepsAsText) {
    const auto loads = [](const std::string& text) {
        std::vector<int> all;
        for (const Step& step : read_steps(text)) all.push_back(step.kind == Step::Kind::engine ? -1 : step.load);
        return all;
    };
    EXPECT_EQ(loads(" engine ,wagon   7,wagon"), (std::vector<int>{-1, 7, 0}));
    EXPECT_EQ(loads("   "), std::vector<int>{});
    EXPECT_EQ(message_of<patterns::InputError>([&] { loads("engine, wagon x"); }),
              "step 2: \"wagon x\" is neither \"engine\" nor \"wagon\" with a load from 0 to 1000");
    for (const char* wrong : {",", "engine,", "engine 5", "wagon5", "wagon 5 5", "wagon -1", "wagon 1001", "wagon 1.5",
                              "Engine", "engine;wagon", "wagon 99999999999999999999", "wagons 5"}) {
        EXPECT_THROW(loads(wrong), patterns::InputError) << wrong;
        const auto result = run({"--steps", wrong});
        EXPECT_EQ(result.status, 1) << wrong;
        EXPECT_EQ(result.out, "") << wrong;
    }
}

TEST(BuilderTest, ManyWagons) {
    // Loads 17, 34, 51, 1, 18 ... : each number from 0 to 66 once in 67 wagons.
    const auto steps = regular_steps(134);
    int sum = 0;
    for (const Step& step : steps) sum += step.load;
    EXPECT_EQ(sum, 2 * 66 * 67 / 2);
    EXPECT_TRUE(contains(run({"--wagons", "500"}).out, "|  500  |"));
    EXPECT_TRUE(contains(run({"--wagons", "500"}).out, "\n9519 m, "));
    EXPECT_TRUE(contains(run({"--wagons", "0"}).out, "\n19 m, 64 t, 4 axles, heaviest axle 16.0 t in the engine\n"));
    for (const char* wrong : {"501", "-1", "", "x"}) EXPECT_EQ(run({"--wagons", wrong}).status, 2);
    EXPECT_EQ(run({"--wagons", "3", "--steps", "engine"}).status, 2);
    EXPECT_EQ(run({"--steps", ""}).out, "0 m, 0 t, 0 axles\n");
}

}  // namespace
