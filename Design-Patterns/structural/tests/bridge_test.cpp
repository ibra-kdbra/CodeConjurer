#include "structural/bridge.hpp"
#include "structural/lessons.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>

namespace {

using namespace patterns::bridge;
using support::contains;

constexpr int far_away = std::numeric_limits<int>::max();
constexpr int far_back = std::numeric_limits<int>::min();

support::Result run(const std::vector<std::string>& options) {
    std::vector<std::string> arguments = {"run", "bridge"};
    arguments.insert(arguments.end(), options.begin(), options.end());
    return support::run({patterns::structural_lessons()}, arguments);
}

std::string drawn_rectangle(int columns, int rows, Cell a, Cell b) {
    TextCanvas canvas(columns, rows);
    Rectangle(canvas, a, b).draw();
    return canvas.text();
}
std::string drawn_line(int columns, int rows, Cell a, Cell b) {
    TextCanvas canvas(columns, rows);
    Line(canvas, a, b).draw();
    return canvas.text();
}

TEST(BridgeTest, CornersInAnyOrder) {
    const std::string expected = ".........\n.+-----+.\n.|     |.\n.+-----+.\n.........\n";
    EXPECT_EQ(drawn_rectangle(9, 5, {1, 1}, {7, 3}), expected);
    EXPECT_EQ(drawn_rectangle(9, 5, {7, 3}, {1, 1}), expected);
    EXPECT_EQ(drawn_rectangle(9, 5, {1, 3}, {7, 1}), expected);
    EXPECT_EQ(drawn_rectangle(9, 5, {7, 1}, {1, 3}), expected);
}

TEST(BridgeTest, SmallRectangles) {
    EXPECT_EQ(drawn_rectangle(3, 3, {1, 1}, {1, 1}), "...\n.+.\n...\n");
    EXPECT_EQ(drawn_rectangle(4, 1, {0, 0}, {3, 0}), "+--+\n");
    EXPECT_EQ(drawn_rectangle(1, 4, {0, 0}, {0, 3}), "+\n|\n|\n+\n");
    EXPECT_EQ(drawn_rectangle(2, 2, {0, 0}, {1, 1}), "++\n++\n");
}

TEST(BridgeTest, WhatLiesOutsideIsCutOff) {
    EXPECT_EQ(drawn_rectangle(4, 3, {-2, -1}, {2, 1}), "  |.\n--+.\n....\n");
    EXPECT_EQ(drawn_rectangle(3, 2, {-5, -5}, {9, 9}), "   \n   \n");  // the canvas is inside of the rectangle
    EXPECT_EQ(drawn_rectangle(3, 2, {5, 5}, {9, 9}), "...\n...\n");
    EXPECT_EQ(drawn_rectangle(3, 2, {far_back, far_back}, {far_away, 1}), "   \n---\n");
    EXPECT_EQ(drawn_line(3, 2, {far_back, 0}, {far_away, 0}), "---\n...\n");
    EXPECT_EQ(drawn_line(3, 2, {1, far_away}, {1, far_back}), ".|.\n.|.\n");
    EXPECT_EQ(drawn_line(3, 3, {far_back + 1, far_back + 1}, {far_away, far_away}), "*..\n.*.\n..*\n");
}

TEST(BridgeTest, Lines) {
    EXPECT_EQ(drawn_line(5, 1, {3, 0}, {1, 0}), ".---.\n");
    EXPECT_EQ(drawn_line(1, 1, {0, 0}, {0, 0}), "-\n");
    EXPECT_EQ(drawn_line(3, 3, {0, 2}, {2, 0}), "..*\n.*.\n*..\n");
    const std::string steep = drawn_line(3, 5, {0, 0}, {2, 4});
    EXPECT_EQ(std::count(steep.begin(), steep.end(), '*'), 5);  // one place in each row
}

TEST(BridgeTest, TheTargetCanBeChanged) {
    TextCanvas text(3, 1);
    SvgPicture picture(3, 1);
    Line line(text, {0, 0}, {2, 0});
    line.draw();
    line.set_target(picture);
    line.draw();
    EXPECT_EQ(text.text(), "---\n");
    EXPECT_TRUE(contains(picture.text(), "<line x1=\"0\" y1=\"0\" x2=\"2\" y2=\"0\"/>"));
}

/// Either side can be extended alone: a new target, and a new shape that is drawn on all of them.
class Recorder : public Target {
public:
    std::string calls;
    void segment(Cell, Cell) override { calls += 's'; }
    void clear(Cell, Cell) override { calls += 'c'; }
    void corner(Cell) override { calls += '+'; }
};
class Cross : public Shape {
public:
    using Shape::Shape;
    void draw() const override {
        target().segment({0, 0}, {2, 2});
        target().segment({2, 0}, {0, 2});
    }
};

TEST(BridgeTest, EitherSideGrowsAlone) {
    Recorder recorder;
    Rectangle(recorder, {0, 0}, {1, 1}).draw();
    EXPECT_EQ(recorder.calls, "cssss++++");
    Line(recorder, {0, 0}, {1, 1}).draw();
    EXPECT_EQ(recorder.calls, "cssss++++s");
    TextCanvas canvas(3, 3);
    Cross(canvas).draw();
    EXPECT_EQ(canvas.text(), "*.*\n.*.\n*.*\n");
}

TEST(BridgeTest, Limits) {
    EXPECT_THROW(TextCanvas(0, 1), std::invalid_argument);
    EXPECT_THROW(TextCanvas(1, 1001), std::invalid_argument);
    EXPECT_THROW(SvgPicture(1001, 1), std::invalid_argument);
    EXPECT_THROW(SvgPicture(1, -1), std::invalid_argument);
    EXPECT_EQ(TextCanvas(1000, 1000).text().size(), 1'001'000U);
}

TEST(BridgeTest, Options) {
    const std::string text = run({"--target", "text"}).out;
    const std::string svg = run({"--target", "svg"}).out;
    EXPECT_EQ(text.compare(0, 50, ".........\n.+-----+.\n.|     |.\n.+-----+.\n.........\n"), 0);
    EXPECT_EQ(svg.compare(0, 5, "<svg "), 0);
    EXPECT_EQ(run({}).out, text + '\n' + svg);
    for (const char* target : {"pdf", "", "TEXT"}) {
        const auto result = run({"--target", target});
        EXPECT_EQ(result.status, 1);
        EXPECT_TRUE(contains(result.err, "known are text, svg"));
    }
}

}  // namespace
