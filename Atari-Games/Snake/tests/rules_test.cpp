#include "rules.h"
#include "simulate.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

using namespace snake;

namespace {

Field field(int width, int height, bool open_edges = false)
{
    Field result;
    result.width = width;
    result.height = height;
    result.open_edges = open_edges;
    return result;
}

std::vector<Cell> cells(const Course& course)
{
    return {course.body().begin(), course.body().end()};
}

/// A snake that fills the field row by row from the upper left, with the given length; the head is the last cell.
std::vector<Cell> winding(int width, int length)
{
    std::vector<Cell> body;
    for (int i = length - 1; i >= 0; --i) {
        const int y = i / width;
        body.push_back({y % 2 == 0 ? i % width : width - 1 - i % width, y});
    }
    return body;
}

} // namespace

TEST(Rules, NewGame)
{
    for (const auto& [width, height] : {std::pair{40, 40}, {5, 5}, {200, 5}, {7, 200}}) {
        const Course course(field(width, height), 1);
        ASSERT_EQ(course.length(), 4);
        EXPECT_EQ(course.direction(), Direction::right);
        EXPECT_EQ(course.points(), 0);
        const int first = course.body().back().x, last = width - 1 - course.head().x;
        EXPECT_LE(std::abs(first - last), 1) << "in the middle";
        for (const Cell cell : course.body())
            EXPECT_EQ(cell.y, height / 2);
        ASSERT_TRUE(course.food());
        const std::vector<Cell> body = cells(course);
        EXPECT_EQ(std::count(body.begin(), body.end(), *course.food()), 0);
    }
}

TEST(Rules, ExampleWithFiveCells)
{
    Course course(field(5, 5), 1, {{2, 2}, {1, 2}, {0, 2}}, Direction::right, {4, 2});
    course.step();
    EXPECT_EQ(course.length(), 3);
    course.step();
    EXPECT_EQ(course.head(), (Cell{4, 2}));
    EXPECT_EQ(cells(course), (std::vector<Cell>{{4, 2}, {3, 2}, {2, 2}, {1, 2}}));
    EXPECT_EQ(course.points(), 10);
    EXPECT_EQ(course.ending(), Ending::none);
    course.step();
    EXPECT_EQ(course.ending(), Ending::wall);
    EXPECT_EQ(course.head(), (Cell{4, 2}));
    course.step(); // nothing happens after the end
    EXPECT_EQ(course.steps(), 2);
}

TEST(Rules, TwoQuickTurnsAreCarriedOutOnePerStep)
{
    Course course(field(20, 20), 1, {{5, 5}, {4, 5}, {3, 5}}, Direction::right, {19, 19});
    course.turn(Direction::up);
    course.turn(Direction::left);
    course.step();
    EXPECT_EQ(course.head(), (Cell{5, 4}));
    course.step();
    EXPECT_EQ(course.head(), (Cell{4, 4}));
    course.step();
    EXPECT_EQ(course.head(), (Cell{3, 4}));
    EXPECT_EQ(course.ending(), Ending::none);
}

TEST(Rules, OppositeDirectionIsIgnored)
{
    Course course(field(20, 20), 1, {{5, 5}, {4, 5}, {3, 5}}, Direction::right, {19, 19});
    course.turn(Direction::left);
    course.step();
    EXPECT_EQ(course.head(), (Cell{6, 5}));
    // Checked against the turn before it, not against the direction now.
    course.turn(Direction::up);
    course.turn(Direction::down);
    course.step();
    EXPECT_EQ(course.head(), (Cell{6, 4}));
    course.step();
    EXPECT_EQ(course.head(), (Cell{6, 3}));
    // The same direction again does not take a place in the queue.
    for (int i = 0; i < 20; ++i)
        course.turn(Direction::up);
    course.turn(Direction::right);
    course.step();
    EXPECT_EQ(course.head(), (Cell{7, 3}));
}

TEST(Rules, TheEndOfTheTailMakesRoom)
{
    // A ring of four cells: the head enters the cell that the tail leaves in the same step.
    const std::vector<Cell> ring = {{2, 2}, {2, 3}, {3, 3}, {3, 2}};
    Course course(field(6, 6), 1, ring, Direction::up, {0, 0});
    course.turn(Direction::right);
    course.step();
    EXPECT_EQ(course.ending(), Ending::none);
    EXPECT_EQ(course.head(), (Cell{3, 2}));
    EXPECT_EQ(course.length(), 4);
    EXPECT_TRUE(course.left_behind() == (Cell{3, 2}));

    // One cell longer, and the same step ends in the body.
    Course longer(field(6, 6), 1, {{2, 2}, {2, 3}, {3, 3}, {3, 2}, {3, 1}}, Direction::up, {0, 0});
    longer.turn(Direction::right);
    longer.step();
    EXPECT_EQ(longer.ending(), Ending::body);
    EXPECT_EQ(longer.head(), (Cell{2, 2}));
}

TEST(Rules, BitingEndsEvenAShortSnake)
{
    Course course(field(10, 10), 1, {{5, 5}, {4, 5}, {3, 5}, {2, 5}, {1, 5}}, Direction::right, {0, 0});
    course.turn(Direction::down);
    course.turn(Direction::left);
    course.turn(Direction::up);
    course.step();
    course.step();
    EXPECT_EQ(course.ending(), Ending::none);
    course.step();
    EXPECT_EQ(course.ending(), Ending::body);
}

TEST(Rules, AllFourEdgesBehaveTheSame)
{
    const struct {
        Direction direction;
        Cell start, last, other_side;
    } edges[] = {
        {Direction::up, {3, 2}, {3, 0}, {3, 5}},
        {Direction::down, {3, 3}, {3, 5}, {3, 0}},
        {Direction::left, {2, 3}, {0, 3}, {6, 3}},
        {Direction::right, {4, 3}, {6, 3}, {0, 3}},
    };
    for (const auto& edge : edges) {
        Course deadly(field(7, 6), 1, {edge.start}, edge.direction, {0, 0});
        deadly.step();
        deadly.step();
        EXPECT_EQ(deadly.head(), edge.last);
        EXPECT_EQ(deadly.ending(), Ending::none) << "the last visible cell is allowed";
        deadly.step();
        EXPECT_EQ(deadly.ending(), Ending::wall);
        EXPECT_EQ(deadly.head(), edge.last);

        Course open(field(7, 6, true), 1, {edge.start}, edge.direction, {1, 1});
        for (int i = 0; i < 3; ++i)
            open.step();
        EXPECT_EQ(open.ending(), Ending::none);
        EXPECT_EQ(open.head(), edge.other_side);
    }
}

TEST(Rules, FoodIsNeverOnTheSnakeAndFair)
{
    // A snake over 60 of 100 cells eats; the new food lies on one of the 39 free cells.
    std::map<std::pair<int, int>, int> places;
    constexpr int rounds = 10000;
    for (int round = 0; round < rounds; ++round) {
        std::vector<Cell> body = winding(10, 60); // ends at (0, 5)
        ASSERT_EQ(body.front(), (Cell{0, 5}));
        Course course(field(10, 10), static_cast<std::uint64_t>(round), body, Direction::down, {0, 6});
        course.step();
        ASSERT_EQ(course.length(), 61);
        ASSERT_TRUE(course.food());
        const Cell food = *course.food();
        ASSERT_EQ(std::count(course.body().begin(), course.body().end(), food), 0);
        ++places[{food.x, food.y}];
    }
    EXPECT_EQ(places.size(), 39u);
    double deviation = 0;
    const double expected = rounds / 39.0;
    for (const auto& [place, count] : places)
        deviation += (count - expected) * (count - expected) / expected;
    EXPECT_LT(deviation, 73.4) << "chi-squared with 38 degrees of freedom, 0.05 % limit";
}

TEST(Rules, FullFieldIsWon)
{
    // 24 of 25 cells are taken, the food is on the last one.
    Course course(field(5, 5), 1, winding(5, 24), Direction::right, {4, 4});
    ASSERT_EQ(course.head(), (Cell{3, 4}));
    course.step();
    EXPECT_EQ(course.ending(), Ending::full);
    EXPECT_EQ(course.length(), 25);
    EXPECT_FALSE(course.food());
    EXPECT_EQ(course.points(), 10);
}

TEST(Rules, SameSeedSameCourse)
{
    const std::string steps = "....u.....l......d....r..u..";
    const auto play = [&](std::uint64_t seed) {
        std::ostringstream text;
        print_course(simulate(field(12, 12, true), seed, steps), text);
        return text.str();
    };
    EXPECT_EQ(play(5), play(5));
    EXPECT_NE(play(5), play(6));
    // The same on every computer; calculated by a separate script.
    EXPECT_EQ(*Course(field(40, 40), 2026).food(), (Cell{31, 34}));
}

TEST(Rules, RandomGamesKeepTheirPromises)
{
    Random random(7);
    for (int game = 0; game < 300; ++game) {
        const bool open = game % 2 == 0;
        Course course(field(5 + game % 6, 5 + game % 4, open), static_cast<std::uint64_t>(game));
        for (int i = 0; i < 2000 && course.ending() == Ending::none; ++i) {
            const int length = course.length();
            if (random.below(3) == 0)
                course.turn(static_cast<Direction>(random.below(4)));
            course.step();
            std::set<std::pair<int, int>> different;
            for (const Cell cell : course.body()) {
                ASSERT_TRUE(cell.x >= 0 && cell.x < course.field().width && cell.y >= 0 && cell.y < course.field().height);
                different.insert({cell.x, cell.y});
            }
            ASSERT_EQ(static_cast<int>(different.size()), course.length());
            ASSERT_TRUE(course.length() == length || course.length() == length + 1);
            ASSERT_EQ(course.points(), 10 * (course.length() - Course::first_length));
        }
        if (open) {
            EXPECT_NE(course.ending(), Ending::wall);
        }
    }
}

TEST(Rules, ImpossibleBeginningsAreRefused)
{
    EXPECT_THROW(Course(field(4, 5), 1), std::invalid_argument);
    EXPECT_THROW(Course(field(5, 201), 1), std::invalid_argument);
    EXPECT_THROW(Course(field(5, 5), 1, {}, Direction::up, {0, 0}), std::invalid_argument);
    EXPECT_THROW(Course(field(5, 5), 1, {{1, 1}, {1, 1}}, Direction::up, {0, 0}), std::invalid_argument);
    EXPECT_THROW(Course(field(5, 5), 1, {{5, 1}}, Direction::up, {0, 0}), std::invalid_argument);
    EXPECT_THROW(Course(field(5, 5), 1, {{1, 1}}, Direction::up, {0, -1}), std::invalid_argument);
}

TEST(Pace, DependsOnTimeOnly)
{
    for (const double frames : {8.0, 30.0, 60.0, 144.0, 1000.0}) {
        Pace pace;
        int steps = 0;
        for (int i = 0; i < static_cast<int>(10 * frames); ++i)
            steps += pace.pass(1 / frames, 12);
        EXPECT_NEAR(steps, 120, 1) << frames << " pictures per second";
        EXPECT_GE(pace.progress(), 0);
        EXPECT_LT(pace.progress(), 1);
    }
}

TEST(Pace, OneStepAfterAnInterruption)
{
    Pace pace;
    EXPECT_EQ(pace.pass(3600, 12), 1);
    EXPECT_EQ(pace.pass(0.3, 60), 1);
    EXPECT_EQ(pace.pass(0.34, 6), 1) << "two steps are due";
    EXPECT_EQ(pace.pass(0, 60), 0);
    EXPECT_EQ(pace.pass(-1, 60), 0);
    pace.start();
    EXPECT_EQ(pace.pass(0.001, 5), 1);
}

TEST(Pace, SlowPicturesDoNotMakeASlowSnakeFaster)
{
    Pace pace;
    int steps = 0;
    for (int i = 0; i < 100; ++i)
        steps += pace.pass(0.3, 1);
    EXPECT_NEAR(steps, 30, 1) << "one step per second for 30 seconds";
}

TEST(Simulate, PrintsTheEndState)
{
    std::ostringstream text;
    Course course(field(6, 5), 1, {{2, 2}, {1, 2}, {0, 2}}, Direction::right, {4, 1});
    course.step();
    print_course(course, text);
    EXPECT_EQ(text.str(), "+------+\n"
                          "|......|\n"
                          "|....*.|\n"
                          "|.oo@..|\n"
                          "|......|\n"
                          "|......|\n"
                          "+------+\n"
                          "points 0  length 3  steps 1  direction right\n"
                          "game running\n");
    std::ostringstream wall;
    print_course(simulate(field(5, 5, true), 1, "u"), wall);
    EXPECT_NE(wall.str().find("+.....+\n:"), std::string::npos) << "open edges look different";
    EXPECT_EQ(simulate(field(5, 5), 1, "....").ending(), Ending::wall);
    EXPECT_EQ(simulate(field(5, 5), 1, "....").steps(), 1);
}
