#include "common/errors.hpp"
#include "creational/abstract_factory.hpp"
#include "creational/lessons.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <stdexcept>

namespace {

using namespace patterns::abstract_factory;
using support::contains;
using support::message_of;

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "abstract-factory"});
    return support::run({patterns::creational_lessons()}, arguments);
}

TEST(AbstractFactoryTest, EveryFamilyHasItsOwnLook) {
    EXPECT_EQ(run({"--family", "express"}).out,
              "express: 3 vehicles, 72 m, 176 t\n"
              "  .-----.  .-------.  .-------.\n"
              " /  0   |  |:  1  :|  |:  2  :|\n"
              "<-------'=='-------'=='-------'\n"
              "  oo oo      oo oo      oo oo\n");
    EXPECT_EQ(run({"--family", "goods"}).out,
              "goods: 3 vehicles, 57 m, 100 t\n"
              "  _______   _______    _______\n"
              " /  0   |  |   1   |  |   2   |\n"
              "<_______|--|_______|--|_______|\n"
              "  oo oo      oo oo      oo oo\n");
    EXPECT_EQ(run({"--family", "toy"}).out,
              "toy: 3 vehicles, 7 m, 4 t\n"
              " _[]__\n"
              "|  0  |  \\  1  /  \\  2  /\n"
              "(_____)~~ \\___/ ~~ \\___/\n"
              " o   o    o   o    o   o\n");
}

TEST(AbstractFactoryTest, AllPartsAreOfTheChosenFamily) {
    for (const std::string family : {"express", "goods", "toy"}) {
        const Train train = assemble(*works_for(family), 5);
        ASSERT_EQ(train.size(), 6U);
        for (std::size_t number = 0; number < train.size(); ++number) EXPECT_EQ(train.vehicle(number).family(), family);
        EXPECT_EQ(works_for(family)->make_coupling()->family(), family);
    }
}

TEST(AbstractFactoryTest, PartsOfTwoFamiliesAreRefused) {
    Train train = assemble(GoodsWorks(), 1);
    EXPECT_EQ(
        message_of<std::invalid_argument>([&] { train.append(GoodsWorks().make_coupling(), ToyWorks().make_wagon()); }),
        "vehicle 2 is of the family \"toy\"; a coupling of the family \"goods\" does not fit it");
    EXPECT_EQ(train.size(), 2U);
    EXPECT_TRUE(
        contains(run({}).out,
                 "parts of two works, taken by hand:\n"
                 "  vehicle 1 is of the family \"express\"; a coupling of the family \"toy\" does not fit it\n"));
}

/// A family that the program does not know.
class PaperWorks : public Works {
    template <class Base>
    struct Paper : Base {
        template <class... Data>
        explicit Paper(Data&&... data) : Base("paper", std::forward<Data>(data)...) {}
        patterns::train::Block look() const override { return {"", "[###]", "", ""}; }
    };

public:
    using Model = patterns::train::Model;
    std::unique_ptr<const Engine> make_engine() const override {
        return std::make_unique<Paper<Engine>>(Model{"engine", 1, 0, 2, 0});
    }
    std::unique_ptr<const Wagon> make_wagon() const override {
        return std::make_unique<Paper<Wagon>>(Model{"wagon", 1, 0, 2, 0});
    }
    std::unique_ptr<const Coupling> make_coupling() const override { return std::make_unique<Paper<Coupling>>(); }
};

TEST(AbstractFactoryTest, ANewFamilyNeedsNoOtherCode) {
    const Train train = assemble(PaperWorks(), 2);
    EXPECT_EQ(train.vehicle(2).family(), "paper");
    EXPECT_EQ(train.drawing(), "\n[ 0 ][###][ 1 ][###][ 2 ]\n\n\n");  // only vehicles have a number
}

TEST(AbstractFactoryTest, Options) {
    EXPECT_TRUE(contains(run({"--family", "toy", "--wagons", "0"}).out, "toy: 1 vehicle, 3 m, 2 t\n"));
    EXPECT_TRUE(contains(run({"--family", "goods", "--wagons", "100"}).out, "goods: 101 vehicles, 1919 m, 1864 t\n"));
    for (const char* wrong : {"wood", "", "Toy"}) {
        const auto result = run({"--family", wrong});
        EXPECT_EQ(result.status, 1);
        EXPECT_EQ(result.out, "");
        EXPECT_TRUE(contains(result.err, "known are express, goods, toy")) << result.err;
    }
    for (const char* wrong : {"-1", "101", "x", ""}) EXPECT_EQ(run({"--wagons", wrong}).status, 2) << wrong;
}

}  // namespace
