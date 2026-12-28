#include "behavioral/lessons.hpp"
#include "behavioral/memento.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <type_traits>

namespace {

using namespace patterns::memento;

// Nobody but the player can make a saved state.
static_assert(!std::is_default_constructible_v<Player::Saved>);
static_assert(!std::is_constructible_v<Player::Saved, int, int, int, std::vector<std::string>>);

TEST(MementoTest, SavedStatesDoNotChange) {
    Player player;
    player.walk(1, 2);
    player.take("rope", 10);
    const Player::Saved saved = player.save();
    const std::string before = player.describe();
    player.take("lamp", 5);
    player.walk(5, 5);
    player.restore(saved);
    EXPECT_EQ(player.describe(), before);
    player.lose_everything();
    player.walk(-9, 0);
    player.restore(saved);  // a second time
    EXPECT_EQ(player.describe(), before);
    EXPECT_EQ(before, "at (1, 2), 10 points, bag: rope");
}

TEST(MementoTest, TheListIsLimited) {
    Player player;
    SaveList list(2);
    for (const char* name : {"a", "b", "c"}) {
        player.walk(1, 0);
        list.store(name, player.save());
    }
    EXPECT_EQ(list.names(), (std::vector<std::string>{"b", "c"}));
    const std::string message = support::message_of<std::out_of_range>([&] { list.find("a"); });
    EXPECT_EQ(message, "no saved state is called \"a\"; known are b, c");
    EXPECT_THROW(SaveList(0), std::invalid_argument);
    EXPECT_THROW(SaveList(1).find("x"), std::out_of_range);
}

TEST(MementoTest, TheSameNameIsReplaced) {
    Player player;
    SaveList list(2);
    list.store("a", player.save());
    list.store("b", player.save());
    player.walk(7, 0);
    list.store("a", player.save());
    EXPECT_EQ(list.names(), (std::vector<std::string>{"b", "a"}));  // nothing else had to go
    player.walk(1, 1);
    player.restore(list.find("a"));
    EXPECT_EQ(player.describe(), "at (7, 0), 0 points, bag: empty");
}

TEST(MementoTest, UnknownNamesEndWithStatus1) {
    const patterns::Catalogue catalogue = {patterns::behavioral_lessons()};
    auto result = support::run(catalogue, {"run", "memento", "--restore", "start"});  // has made room for "cave"
    EXPECT_EQ(result.status, 1);
    EXPECT_TRUE(support::contains(result.err, "\"start\"; known are bridge, cave"));
    result = support::run(catalogue, {"run", "memento", "--restore", "start", "--limit", "3"});
    EXPECT_EQ(result.status, 0);
}

}  // namespace
