#include "creational/train.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <stdexcept>
#include <type_traits>

namespace {

using namespace patterns::train;
using support::message_of;

static_assert(!std::is_copy_constructible_v<Train>);
static_assert(std::is_nothrow_move_constructible_v<Train>);

std::unique_ptr<GoodsWagon> wagon(int load = 0) { return std::make_unique<GoodsWagon>(load); }
std::unique_ptr<GoodsCoupling> coupling() { return std::make_unique<GoodsCoupling>(); }

Train train_with(std::size_t wagons) {
    Train train;
    train.set_engine(std::make_unique<GoodsEngine>());
    while (train.size() <= wagons) train.append(coupling(), wagon());
    return train;
}

TEST(TrainTest, Drawing) {
    EXPECT_EQ(example_train().drawing(),
              "  _______   _______    _______    _______\n"
              " /  0   |  |   1   |  |   2   |  |   3   |\n"
              "<_______|--|_______|--|_______|--|_______|\n"
              "  oo oo      oo oo      oo oo      oo oo\n");
    EXPECT_EQ(train_with(0).drawing(), "  _______\n /  0   |\n<_______|\n  oo oo\n");
}

TEST(TrainTest, NumbersWithThreeDigitsDoNotMoveAnything) {
    const std::string drawing = train_with(999).drawing();
    const std::size_t width = drawing.find('\n', drawing.find('\n') + 1) - drawing.find('\n') - 1;
    EXPECT_EQ(width, 9U + 999 * 11);
    EXPECT_TRUE(support::contains(drawing, "|   9   |  |  10   |"));
    EXPECT_TRUE(support::contains(drawing, "|  99   |  |  100  |"));
    EXPECT_TRUE(support::contains(drawing, "|  999  |\n"));
}

TEST(TrainTest, Sums) {
    const Train train = example_train();
    EXPECT_EQ(train.size(), 4U);
    EXPECT_EQ(train.length(), 76);
    EXPECT_EQ(train.mass(), 64 + 3 * 18 + 12 + 66);
    EXPECT_EQ(train.vehicle(2).load(), 66);
    EXPECT_EQ(train.vehicle(2).mass(), 84);
    EXPECT_EQ(train.vehicle(0).family(), "goods");
    EXPECT_THROW(train.vehicle(4), std::out_of_range);
}

TEST(TrainTest, ATrainWithoutVehicles) {
    const Train empty;
    EXPECT_EQ(empty.size(), 0U);
    EXPECT_EQ(empty.length(), 0);
    EXPECT_EQ(empty.mass(), 0);
    EXPECT_EQ(empty.drawing(), "");
    EXPECT_THROW(empty.vehicle(0), std::out_of_range);
}

/// Belongs to a family that no other part has.
struct OtherCoupling : Coupling {
    OtherCoupling() : Coupling("rope") {}
    Block look() const override { return {}; }
};
struct OtherWagon : Wagon {
    OtherWagon() : Wagon("rope", {"cart", 1, 1, 1, 1}) {}
    Block look() const override { return {}; }
};

TEST(TrainTest, RefusedVehiclesLeaveTheTrainAsItWas) {
    Train train;
    EXPECT_EQ(message_of<std::invalid_argument>([&] { train.append(coupling(), wagon()); }),
              "vehicle 0 has to be an engine, not a wagon");
    EXPECT_EQ(message_of<std::invalid_argument>([&] { train.set_engine(nullptr); }), "vehicle 0 is missing");
    train.set_engine(std::make_unique<GoodsEngine>());
    train.append(coupling(), wagon(66));
    const std::string before = train.drawing();

    EXPECT_EQ(message_of<std::invalid_argument>([&] { train.set_engine(std::make_unique<GoodsEngine>()); }),
              "vehicle 2 cannot be an engine: the train has one already");
    EXPECT_EQ(message_of<std::invalid_argument>([&] { train.append(coupling(), wagon(67)); }),
              "vehicle 2 has a load of 67 t; 0 to 66 t are allowed for this wagon");
    EXPECT_EQ(message_of<std::invalid_argument>([&] { train.append(coupling(), nullptr); }), "vehicle 2 is missing");
    EXPECT_EQ(message_of<std::invalid_argument>([&] { train.append(nullptr, wagon()); }), "vehicle 2 has no coupling");
    EXPECT_EQ(message_of<std::invalid_argument>([&] { train.append(std::make_unique<OtherCoupling>(), wagon()); }),
              "vehicle 1 is of the family \"goods\"; a coupling of the family \"rope\" does not fit it");
    EXPECT_EQ(message_of<std::invalid_argument>([&] { train.append(coupling(), std::make_unique<OtherWagon>()); }),
              "vehicle 2 is of the family \"rope\"; a coupling of the family \"goods\" does not fit it");
    EXPECT_EQ(train.drawing(), before);
    EXPECT_EQ(train.mass(), 64 + 84);

    Train longest = train_with(999);
    EXPECT_EQ(message_of<std::invalid_argument>([&] { longest.append(coupling(), wagon()); }),
              "vehicle 1000 is too many: a train has at most 999 wagons");
    EXPECT_EQ(longest.size(), 1000U);
}

TEST(TrainTest, ImpossibleVehicles) {
    struct Any : Wagon {
        explicit Any(Model model, int load = 0) : Wagon("any", std::move(model)) { set_load(load); }
        Block look() const override { return {}; }
    };
    EXPECT_NO_THROW(Any({"", 1, 0, 1, 0}));
    EXPECT_NO_THROW(Any({"", 1000, 1000, 1000, 1000}, 1000));
    for (const Model& wrong :
         std::vector<Model>{{"", 0, 1, 1, 0}, {"", 1, -1, 1, 0}, {"", 1, 1, 0, 0}, {"", 1, 1, 1, -1}}) {
        EXPECT_THROW(Any{wrong}, std::invalid_argument);
    }
    EXPECT_THROW(Any({"", 1001, 1, 1, 0}), std::invalid_argument);
    EXPECT_THROW(Any({"", 1, 1, 1, 0}, -1), std::invalid_argument);
    EXPECT_THROW(Any({"", 1, 1, 1, 0}, 1001), std::invalid_argument);
}

/// Counts how many of its kind exist.
struct Counted : GoodsWagon {
    explicit Counted(int& living) : living_(&living) { ++living; }
    Counted(const Counted&) = delete;
    ~Counted() override { --*living_; }

private:
    int* living_;
};

TEST(TrainTest, EverythingInATrainEndsWithIt) {
    int living = 0;
    {
        Train train = train_with(0);
        for (int i = 0; i < 3; ++i) train.append(coupling(), std::make_unique<Counted>(living));
        EXPECT_EQ(living, 3);
        EXPECT_THROW(train.append(nullptr, std::make_unique<Counted>(living)), std::invalid_argument);
        EXPECT_EQ(living, 3);  // the refused one is gone

        Train moved = std::move(train);
        EXPECT_EQ(train.size(), 0U);  // NOLINT: this is what the test is about
        EXPECT_EQ(moved.size(), 4U);
        train = std::move(moved);
        EXPECT_EQ(moved.size(), 0U);
        EXPECT_EQ(living, 3);
        train = train_with(1);
        EXPECT_EQ(living, 0);
    }
}

}  // namespace
