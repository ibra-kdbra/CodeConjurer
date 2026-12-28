#include "common/errors.hpp"
#include "creational/lessons.hpp"
#include "creational/prototype.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <stdexcept>
#include <type_traits>

namespace {

using namespace patterns::prototype;
using support::contains;
using support::message_of;

// A copy through the base type would lose a part of the wagon.
static_assert(!std::is_copy_constructible_v<CatalogueWagon>);
static_assert(!std::is_copy_assignable_v<TankWagon>);

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "prototype"});
    return support::run({patterns::creational_lessons()}, arguments);
}

TEST(PrototypeTest, ACopyMadeThroughTheBaseTypeIsComplete) {
    Serials serials;
    const TankWagon milk("milk", 40);
    const CatalogueWagon& through_the_base = milk;
    const std::unique_ptr<CatalogueWagon> copy = through_the_base.clone(serials);
    EXPECT_NE(dynamic_cast<const TankWagon*>(copy.get()), nullptr);
    EXPECT_EQ(copy->describe(), "tank wagon with 40 t of milk");
    EXPECT_EQ(copy->mass(), milk.mass());
    EXPECT_EQ(copy->family(), milk.family());
    EXPECT_EQ(copy->model().kind, "tank wagon");
    EXPECT_EQ(copy->look(), milk.look());
}

TEST(PrototypeTest, CopyAndOriginalChangeIndependently) {
    Serials serials;
    DiningCar original({"soup"});
    const auto copy = original.clone(serials);
    dynamic_cast<DiningCar&>(*copy).offer("cake");
    EXPECT_EQ(original.describe(), "dining car with soup");
    original.offer("rice");
    EXPECT_EQ(copy->describe(), "dining car with soup, cake");

    TankWagon tank("milk", 40);
    const auto second = tank.clone(serials);
    tank.fill("oil", 1);
    EXPECT_EQ(second->describe(), "tank wagon with 40 t of milk");
    EXPECT_EQ(second->load(), 40);
}

TEST(PrototypeTest, ACarriedWagonIsCopiedAsWell) {
    Serials serials;
    auto inner = std::make_unique<Transporter>();
    inner->carry(std::make_unique<TankWagon>("oil", 9));
    auto outer = std::make_unique<Transporter>();
    outer->carry(std::move(inner));
    const std::string before = "transporter that carries a transporter that carries a tank wagon with 9 t of oil";
    EXPECT_EQ(outer->describe(), before);
    EXPECT_EQ(outer->load(), 20 + 22 + 9);
    const auto copy = outer->clone(serials);
    outer->carry(nullptr);
    EXPECT_EQ(outer->describe(), "empty transporter");
    EXPECT_EQ(outer->load(), 0);
    outer->carry(std::make_unique<Transporter>());
    EXPECT_EQ(outer->describe(), "transporter that carries an empty transporter");
    outer.reset();
    EXPECT_EQ(copy->describe(), before);
    EXPECT_EQ(copy->load(), 51);
    EXPECT_EQ(serials.next(), 2);  // the wagons on top have used none
}

TEST(PrototypeTest, EveryCopyHasItsOwnSerialNumber) {
    WagonCatalogue catalogue = example_catalogue();
    const auto first = catalogue.order("tank");
    const auto second = catalogue.order("diner");
    const auto copy_of_a_copy = first->clone(catalogue.serials());
    const auto and_again = copy_of_a_copy->clone(catalogue.serials());
    EXPECT_EQ(first->serial(), 1);
    EXPECT_EQ(second->serial(), 2);
    EXPECT_EQ(copy_of_a_copy->serial(), 3);
    EXPECT_EQ(and_again->serial(), 4);
    EXPECT_EQ(and_again->describe(), first->describe());
    EXPECT_EQ(TankWagon("milk", 1).serial(), 0);
    const TankWagon without_clone(dynamic_cast<const TankWagon&>(*first));
    EXPECT_EQ(without_clone.describe(), first->describe());
    EXPECT_EQ(without_clone.serial(), 0);  // none, instead of the one of another wagon
}

struct HeatedTank : TankWagon {
    HeatedTank() : TankWagon("tar", 30) {}  // forgets duplicate(), so TankWagon would copy only its own part
};
struct Bare : CatalogueWagon {
    Bare() : CatalogueWagon({"bare", 1, 1, 1, 1}) {}
    std::string describe() const override { return "bare"; }
    patterns::train::Block look() const override { return {}; }

private:
    std::unique_ptr<CatalogueWagon> duplicate() const override { return nullptr; }
};

TEST(PrototypeTest, IncompleteCopiesAreNoticed) {
    Serials serials;
    EXPECT_THROW(HeatedTank().clone(serials), std::logic_error);
    EXPECT_THROW(Bare().clone(serials), std::logic_error);
    EXPECT_EQ(serials.next(), 1);  // no number is lost
}

TEST(PrototypeTest, WrongLoadsChangeNothing) {
    TankWagon tank("milk", 40);
    EXPECT_THROW(tank.fill("lead", 1001), std::invalid_argument);
    EXPECT_THROW(tank.fill("air", -1), std::invalid_argument);
    EXPECT_EQ(tank.describe(), "tank wagon with 40 t of milk");
    // More than allowed is possible in the yard, but not in a train.
    tank.fill("lead", 61);
    patterns::train::Train train;
    train.set_engine(std::make_unique<patterns::train::GoodsEngine>());
    Serials serials;
    EXPECT_EQ(message_of<std::invalid_argument>(
                  [&] { train.append(std::make_unique<patterns::train::GoodsCoupling>(), tank.clone(serials)); }),
              "vehicle 1 has a load of 61 t; 0 to 60 t are allowed for this tank wagon");
}

TEST(PrototypeTest, TheCatalogue) {
    WagonCatalogue catalogue = example_catalogue();
    EXPECT_EQ(message_of<patterns::InputError>([&] { catalogue.order("sleeper"); }),
              "the catalogue has no wagon \"sleeper\"; known are diner, tank, transporter");
    EXPECT_THROW(catalogue.add("tank", std::make_unique<TankWagon>("milk", 1)), std::invalid_argument);
    EXPECT_THROW(catalogue.add("nothing", nullptr), std::invalid_argument);
    const auto changed = catalogue.order("tank");
    dynamic_cast<TankWagon&>(*changed).fill("water", 55);
    EXPECT_EQ(catalogue.order("tank")->describe(), "tank wagon with 40 t of milk");
}

TEST(PrototypeTest, Scene) {
    EXPECT_EQ(run({"--wagon", "diner", "--wagon", "transporter", "--wagon", "tank"}).out,
              "  _______   _______     _____     _______\n"
              " /  0   |  |=  1  =|   [  2  ]   (   3   )\n"
              "<_______|--|_______|--=========--(_______)\n"
              "  oo oo      oo oo     ooo ooo     oo oo\n"
              "wagon 1: serial number 1, dining car with soup, bread\n"
              "wagon 2: serial number 2, transporter that carries a tank wagon with 9 t of oil\n"
              "wagon 3: serial number 3, tank wagon with 40 t of milk\n");
    EXPECT_TRUE(contains(run({}).out,
                         "wagon 1: serial number 1, tank wagon with 40 t of milk\n"
                         "wagon 2: serial number 3, tank wagon with 55 t of water\n"
                         "wagon 3: serial number 2, tank wagon with 55 t of water\n"
                         "wagon 4: serial number 4, transporter that carries a tank wagon with 9 t of oil\n"));
    const auto result = run({"--wagon", "sleeper"});
    EXPECT_EQ(result.status, 1);
    EXPECT_EQ(result.out, "");
}

}  // namespace
