#include "behavioral/command.hpp"
#include "behavioral/lessons.hpp"
#include "common/errors.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <random>

namespace {

using namespace patterns::command;
using support::contains;
using support::message_of;

CommandPtr seat(std::size_t number, const std::string& guest) { return std::make_unique<Seat>(number, guest); }
CommandPtr free_seat(std::size_t number) { return std::make_unique<Free>(number); }
CommandPtr swap_seats(std::size_t one, std::size_t other) { return std::make_unique<Swap>(one, other); }

using Guests = std::vector<std::string>;

Guests guests(const SeatingPlan& plan) {
    Guests result;
    for (std::size_t number = 1; number <= plan.size(); ++number) result.push_back(plan.guest(number));
    return result;
}

support::Result script(const std::string& text, const std::string& seats = "4") {
    return support::run({patterns::behavioral_lessons()}, {"run", "command", "--seats", seats, "--script", "-"}, text);
}

TEST(CommandTest, ThePlanRefusesWhatCannotBe) {
    SeatingPlan plan(2);
    plan.take(1, "Anna");
    EXPECT_EQ(message_of<std::logic_error>([&] { plan.take(1, "Ben"); }), "seat 1 is taken by \"Anna\"");
    EXPECT_EQ(message_of<std::logic_error>([&] { plan.take(2, "Anna"); }), "\"Anna\" sits on seat 1 already");
    EXPECT_EQ(message_of<std::logic_error>([&] { plan.leave(2); }), "nobody sits on seat 2");
    EXPECT_THROW(plan.take(2, ""), std::invalid_argument);
    for (const std::size_t wrong : {std::size_t{0}, std::size_t{3}, static_cast<std::size_t>(-1)}) {
        EXPECT_THROW(plan.guest(wrong), std::out_of_range);
        EXPECT_THROW(plan.take(wrong, "Ben"), std::out_of_range);
        EXPECT_THROW(plan.leave(wrong), std::out_of_range);
        EXPECT_THROW(plan.swap(1, wrong), std::out_of_range);
        EXPECT_THROW(plan.swap(wrong, 1), std::out_of_range);
    }
    EXPECT_EQ(guests(plan), (Guests{"Anna", ""}));
}

TEST(CommandTest, UndoAndRedoOfEachCommand) {
    Planner planner(3);
    EXPECT_FALSE(planner.undo());
    EXPECT_FALSE(planner.redo());
    planner.execute(seat(1, "Anna"));
    planner.execute(swap_seats(1, 3));
    planner.execute(free_seat(3));
    const std::vector<Guests> states = {{"", "", ""}, {"Anna", "", ""}, {"", "", "Anna"}, {"", "", ""}};
    for (int round = 0; round < 3; ++round) {  // more than once, because undo and redo change the commands
        for (std::size_t step = 3; step > 0; --step) {
            EXPECT_EQ(guests(planner.plan()), states[step]);
            EXPECT_TRUE(planner.undo());
        }
        EXPECT_FALSE(planner.undo());
        for (std::size_t step = 0; step < 3; ++step) {
            EXPECT_EQ(guests(planner.plan()), states[step]);
            EXPECT_TRUE(planner.redo());
        }
        EXPECT_FALSE(planner.redo());
    }
}

TEST(CommandTest, ANewCommandDropsWhatCouldBeDoneAgain) {
    Planner planner(3);
    for (const char* guest : {"Anna", "Ben"}) planner.execute(seat(guest[0] == 'A' ? 1 : 2, guest));
    planner.undo();
    planner.undo();
    planner.execute(seat(3, "Clara"));
    EXPECT_FALSE(planner.redo());
    EXPECT_EQ(guests(planner.plan()), (Guests{"", "", "Clara"}));
    EXPECT_TRUE(planner.undo());
    EXPECT_FALSE(planner.undo());
}

TEST(CommandTest, AFailedCommandChangesNothing) {
    Planner planner(2);
    planner.execute(seat(1, "Anna"));
    planner.execute(seat(2, "Ben"));
    planner.undo();
    EXPECT_THROW(planner.execute(seat(1, "Clara")), std::logic_error);
    EXPECT_THROW(planner.execute(free_seat(2)), std::logic_error);
    EXPECT_THROW(planner.execute(swap_seats(1, 3)), std::out_of_range);
    EXPECT_THROW(planner.execute(nullptr), std::invalid_argument);
    EXPECT_EQ(guests(planner.plan()), (Guests{"Anna", ""}));
    EXPECT_TRUE(planner.redo());  // not even this has been forgotten
    EXPECT_EQ(guests(planner.plan()), (Guests{"Anna", "Ben"}));
}

TEST(CommandTest, APartyIsOneStep) {
    Planner planner(3);
    planner.execute(seat(1, "Anna"));
    auto party = std::make_unique<Party>();
    party->add(swap_seats(1, 3));
    party->add(seat(1, "Ben"));  // only possible after the first one, so the order of undo matters
    party->add(seat(2, "Clara"));
    planner.execute(std::move(party));
    EXPECT_EQ(guests(planner.plan()), (Guests{"Ben", "Clara", "Anna"}));
    planner.undo();
    EXPECT_EQ(guests(planner.plan()), (Guests{"Anna", "", ""}));
    planner.redo();
    EXPECT_EQ(guests(planner.plan()), (Guests{"Ben", "Clara", "Anna"}));
}

TEST(CommandTest, APartyIsSeatedAsAWholeOrNotAtAll) {
    Planner planner(3);
    planner.execute(seat(3, "Anna"));
    auto inner = std::make_unique<Party>();  // parties can contain parties
    inner->add(free_seat(3));
    inner->add(seat(3, "Ben"));
    auto party = std::make_unique<Party>();
    party->add(std::move(inner));
    party->add(seat(1, "Clara"));
    party->add(seat(4, "David"));  // fails
    EXPECT_THROW(planner.execute(std::move(party)), std::out_of_range);
    EXPECT_EQ(guests(planner.plan()), (Guests{"", "", "Anna"}));
    EXPECT_TRUE(planner.undo());  // Anna, not a rest of the party
    EXPECT_FALSE(planner.undo());
    EXPECT_THROW(Party().add(nullptr), std::invalid_argument);
}

TEST(CommandTest, ScriptsReportWhatIsWrong) {
    const struct {
        const char* text;
        const char* message;
    } cases[] = {
        {"seat 5 Anna", "line 1: there is no seat 5, only 1 to 4"},
        {"seat 0 Anna", "line 1: there is no seat 0"},
        {"seat 1 Anna\n\nseat 1 Ben", "line 3: seat 1 is taken by \"Anna\""},
        {"seat 1 Anna\nseat 2 Anna", "line 2: \"Anna\" sits on seat 1 already"},
        {"seat 1", "line 1: a guest needs a name"},
        {"seat Anna 1", "line 1: \"Anna\" is no number of a seat"},
        {"seat -1 Anna", "line 1: \"-1\" is no number of a seat"},
        {"seat", "line 1: \"\" is no number of a seat"},
        {"free 1", "line 1: nobody sits on seat 1"},
        {"free 1 2", "line 1: there is too much behind \"free\""},
        {"swap 1", "line 1: \"\" is no number of a seat"},
        {"swap 1 9", "line 1: there is no seat 9"},
        {"swap 1 2 3", "line 1: there is too much behind \"swap\""},
        {"dance 1", "line 1: unknown command \"dance\""},
        {"undo 3", "line 1: there is too much behind \"undo\""},
        {"end", "line 1: \"end\" without \"party\""},
        {"party\nundo", "line 2: \"undo\" is not possible before the \"end\" of a party"},
        {"party\nparty", "line 2: \"party\" is not possible before the \"end\" of a party"},
        {"party\nseat 1 Anna", "the \"end\" of a party is missing"},
        {"party\nseat 1 Anna\nseat 1 Ben\nend", "line 4: seat 1 is taken by \"Anna\""},
    };
    for (const auto& c : cases) {
        const auto result = script(c.text);
        EXPECT_EQ(result.status, 1) << c.text;
        EXPECT_TRUE(contains(result.err, c.message)) << result.err;
    }
    EXPECT_EQ(script("seat 1 " + std::string(40, 'x')).status, 0);
    EXPECT_TRUE(contains(script("seat 1 " + std::string(41, 'x')).err, "a name can have up to 40 characters"));
}

TEST(CommandTest, ScriptsWork) {
    EXPECT_EQ(script("").status, 0);
    EXPECT_EQ(script("undo\nredo\nshow").out, "nothing to take back\nnothing to do again\nall seats are free\n");
    EXPECT_EQ(script("seat 4 Ben\nseat 1 Anna\nshow").out, "1 Anna, 4 Ben\n");
    EXPECT_EQ(script("seat 1 Anna\r\nshow\r\n\r\n").out, "1 Anna\n");                // line ends of Windows
    EXPECT_EQ(script("  seat  1   Anna van Berg \nshow").out, "1 Anna van Berg\n");  // spaces inside stay
    EXPECT_EQ(script("seat 1 Zo\xc3\xab\nshow").out, "1 Zo\xc3\xab\n");
    EXPECT_EQ(script("seat 1 a\xff\nshow").out, "1 a\xef\xbf\xbd\n");
    EXPECT_EQ(script("party\nend\nundo\nundo\n").out, "nothing to take back\n");  // a party of nobody is a step
    EXPECT_EQ(script("seat 1 Anna\nswap 1 1\nshow").out, "1 Anna\n");
    EXPECT_EQ(script("seat 1000 Anna\nshow", "1000").out, "1000 Anna\n");
}

TEST(CommandTest, ScriptsFromFiles) {
    const patterns::Catalogue catalogue = {patterns::behavioral_lessons()};
    const std::string file = testing::TempDir() + "patterns_command_script.txt";
    std::ofstream(file) << "seat 6 Anna\nshow\n";
    EXPECT_EQ(support::run(catalogue, {"run", "command", "--script", file}).out, "6 Anna\n");
    std::remove(file.c_str());
    EXPECT_EQ(support::run(catalogue, {"run", "command", "--script", file}).status, 1);
#ifndef _WIN32
    EXPECT_EQ(support::run(catalogue, {"run", "command", "--script", testing::TempDir()}).status, 1);  // a folder
#endif
}

/// Random commands, possible and impossible ones, compared with a plain list of names.
TEST(CommandTest, UndoOfEverythingGivesBackTheStart) {
    std::mt19937 random(3);
    const auto below = [&random](std::size_t limit) { return static_cast<std::size_t>(random()) % limit; };
    int refused = 0;
    for (int round = 0; round < 200; ++round) {
        Planner planner(5);
        Guests model(5);
        std::vector<Guests> before;  // the model before each step that can be taken back
        std::vector<Guests> after;   // and after each step that can be done again

        // Changes the model and returns false, or leaves it half changed, if the command is impossible.
        const auto change = [&](Guests& list, CommandPtr& command) {
            const std::size_t one = below(5);
            const std::size_t other = below(5);
            const std::string guest(1, static_cast<char>('a' + below(7)));
            switch (below(3)) {
                case 0:
                    command = seat(one + 1, guest);
                    if (!list[one].empty() || std::count(list.begin(), list.end(), guest) != 0) return false;
                    list[one] = guest;
                    return true;
                case 1:
                    command = free_seat(one + 1);
                    if (list[one].empty()) return false;
                    list[one].clear();
                    return true;
                default:
                    command = swap_seats(one + 1, other + 1);
                    std::swap(list[one], list[other]);
                    return true;
            }
        };
        for (int step = 0; step < 60; ++step) {
            const std::size_t choice = below(10);
            if (choice < 2) {
                ASSERT_EQ(planner.undo(), !before.empty());
                if (before.empty()) continue;
                after.push_back(model);
                model = before.back();
                before.pop_back();
            } else if (choice < 3) {
                ASSERT_EQ(planner.redo(), !after.empty());
                if (after.empty()) continue;
                before.push_back(model);
                model = after.back();
                after.pop_back();
            } else {
                Guests next = model;
                bool possible = true;
                CommandPtr command;
                if (choice < 6) {
                    auto party = std::make_unique<Party>();
                    for (std::size_t i = below(4); i > 0; --i) {
                        CommandPtr part;
                        possible = change(next, part) && possible;
                        party->add(std::move(part));
                        if (!possible) break;
                    }
                    command = std::move(party);
                } else {
                    possible = change(next, command);
                }
                if (possible) {
                    planner.execute(std::move(command));
                    before.push_back(model);
                    after.clear();
                    model = next;
                } else {
                    ASSERT_THROW(planner.execute(std::move(command)), std::logic_error);
                    ++refused;
                }
            }
            ASSERT_EQ(guests(planner.plan()), model);
        }
        const std::size_t steps = before.size();
        const Guests end = model;
        for (; !before.empty(); before.pop_back()) {
            ASSERT_TRUE(planner.undo());
            ASSERT_EQ(guests(planner.plan()), before.back());
        }
        EXPECT_FALSE(planner.undo());
        EXPECT_EQ(guests(planner.plan()), Guests(5));
        for (std::size_t i = 0; i < steps; ++i) EXPECT_TRUE(planner.redo());
        EXPECT_EQ(guests(planner.plan()), end);
    }
    EXPECT_GT(refused, 100);
}

}  // namespace
