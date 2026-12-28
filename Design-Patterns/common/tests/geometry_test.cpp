#include "common/geometry.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <iomanip>
#include <limits>
#include <random>
#include <sstream>

namespace {

using patterns::Point;
using patterns::Rectangle;

TEST(PointTest, Arithmetic) {
    const Point a{1, 2};
    const Point b{3, 5};
    EXPECT_EQ(a + b, (Point{4, 7}));
    EXPECT_EQ(b - a, (Point{2, 3}));
    EXPECT_EQ(-a, (Point{-1, -2}));  // a is a constant
    EXPECT_EQ(b * 2, (Point{6, 10}));
    EXPECT_EQ(2 * b, (Point{6, 10}));
    EXPECT_EQ(b / 2, (Point{1.5, 2.5}));
    Point place = a;
    EXPECT_EQ(place += b, (Point{4, 7}));
    EXPECT_EQ(place -= a, b);
    EXPECT_NE(a, (Point{1, 3}));
    EXPECT_NE(a, (Point{2, 2}));
    EXPECT_TRUE(std::isinf((a / 0.0).x));
}

TEST(PointTest, WritesAndReads) {
    std::ostringstream out;
    out << Point{1.5, 2};
    EXPECT_EQ(out.str(), "(1.5, 2)");
    std::ostringstream wide;
    wide << std::setw(10) << Point{1.5, 2} << '|';
    EXPECT_EQ(wide.str(), "  (1.5, 2)|");

    std::istringstream in("(1.5, 2) ( 3 ,-4e1 )(5,6)");
    Point a;
    Point b;
    Point c;
    ASSERT_TRUE(in >> a >> b >> c);
    EXPECT_EQ(a, (Point{1.5, 2}));
    EXPECT_EQ(b, (Point{3, -40}));
    EXPECT_EQ(c, (Point{5, 6}));
}

TEST(PointTest, RandomPointsSurviveTheRoundTrip) {
    std::mt19937_64 random(2);
    const auto number = [&random] {
        return std::ldexp(static_cast<double>(static_cast<std::int64_t>(random())), static_cast<int>(random() % 400) - 230);
    };
    for (int i = 0; i < 1000; ++i) {
        const Point point{number(), number()};
        std::stringstream text;
        text << point;
        Point read;
        ASSERT_TRUE(text >> read) << text.str();
        EXPECT_EQ(read, point);
    }
    std::stringstream special;
    special << Point{std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
    Point read;
    ASSERT_TRUE(special >> read);
    EXPECT_TRUE(std::isinf(read.x) && read.y < 0);
}

TEST(PointTest, FailedReadingChangesNothing) {
    for (const char* wrong : {"", "(", "(1", "(1,", "(1,2", "1,2)", "(1;2)", "(1,2]", "(x,2)", "(1,)", "(1 1,2)", "(,2)",
                              "(1111111111111111111111111111111111111111111111111111111111111111111111,2)"}) {
        std::istringstream in(wrong);
        Point point{7, 8};
        EXPECT_FALSE(in >> point) << wrong;
        EXPECT_EQ(point, (Point{7, 8})) << wrong;
    }
}

TEST(RectangleTest, FromSizeAndFromCorners) {
    const Rectangle a = Rectangle::from_size({10, 20}, 30, 5);
    EXPECT_EQ(a.left(), 10);
    EXPECT_EQ(a.right(), 40);
    EXPECT_EQ(a.bottom(), 20);
    EXPECT_EQ(a.top(), 25);
    EXPECT_EQ(a.width(), 30);
    EXPECT_EQ(a.height(), 5);
    for (const auto& [one, other] : {std::pair<Point, Point>{{10, 20}, {40, 25}}, {{40, 25}, {10, 20}},
                                     {{10, 25}, {40, 20}}, {{40, 20}, {10, 25}}}) {
        EXPECT_EQ(Rectangle::from_corners(one, other), a);
    }
    EXPECT_THROW(Rectangle::from_size({0, 0}, -1, 1), std::invalid_argument);
    EXPECT_THROW(Rectangle::from_size({0, 0}, 1, -1), std::invalid_argument);
    EXPECT_THROW(Rectangle::from_size({0, 0}, std::nan(""), 1), std::invalid_argument);
}

TEST(RectangleTest, Moves) {
    Rectangle a = Rectangle::from_size({1, 2}, 3, 4);
    a.move_by({10, -1});
    EXPECT_EQ(a, Rectangle::from_size({11, 1}, 3, 4));
    a.move_to({0, 0});
    EXPECT_EQ(a, Rectangle::from_size({0, 0}, 3, 4));
    EXPECT_NE(a, Rectangle::from_size({0, 0}, 3, 5));
}

TEST(RectangleTest, ContainsItsLeftAndLowerEdgeOnly) {
    const Rectangle a = Rectangle::from_size({1, 1}, 2, 3);
    EXPECT_TRUE(a.contains({1, 1}));
    EXPECT_TRUE(a.contains({2, 3.9}));
    EXPECT_FALSE(a.contains({3, 2}));
    EXPECT_FALSE(a.contains({2, 4}));
    EXPECT_FALSE(a.contains({0.9, 2}));
    EXPECT_FALSE(a.contains({2, 0.9}));
}

TEST(RectangleTest, EmptyOnes) {
    EXPECT_TRUE(Rectangle().empty());
    EXPECT_TRUE(Rectangle::from_size({1, 1}, 0, 5).empty());
    EXPECT_TRUE(Rectangle::from_size({1, 1}, 5, 0).empty());
    EXPECT_FALSE(Rectangle::from_size({1, 1}, 5, 1).empty());
    EXPECT_FALSE(Rectangle::from_size({1, 1}, 0, 5).contains({1, 1}));
}

TEST(RectangleTest, IntersectionAndUnion) {
    const Rectangle a = Rectangle::from_size({0, 0}, 4, 4);
    const Rectangle b = Rectangle::from_size({2, 3}, 5, 5);
    EXPECT_EQ(a.intersection(b), Rectangle::from_size({2, 3}, 2, 1));
    EXPECT_EQ(b.intersection(a), a.intersection(b));
    EXPECT_EQ(a.united(b), Rectangle::from_corners({0, 0}, {7, 8}));
    EXPECT_TRUE(a.intersection(Rectangle::from_size({4, 0}, 1, 1)).empty());  // side by side
    EXPECT_TRUE(a.intersection(Rectangle::from_size({9, 9}, 1, 1)).empty());
    EXPECT_EQ(a.united(Rectangle()), a);
    EXPECT_EQ(Rectangle().united(a), a);
    EXPECT_EQ(a.united(Rectangle::from_size({100, 100}, 0, 5)), a);
}

}  // namespace
