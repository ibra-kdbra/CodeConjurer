#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "camera.hpp"
#include "pacer.hpp"
#include "palette.hpp"
#include "stroke_text.hpp"

using namespace verlet;
using namespace verlet::viewer;

namespace {

TEST(Camera, FitShowsTheWholeBoxInTheMiddle) {
    Camera camera({1000, 500}, {100, 100});
    const Vec2 low = camera.to_pixel({0, 0});
    const Vec2 high = camera.to_pixel({100, 100});
    EXPECT_GT(low.y, 0);
    EXPECT_LT(high.y, 500);
    EXPECT_NEAR(low.x + high.x, 1000, 1e-9);
    EXPECT_NEAR(high.x - low.x, high.y - low.y, 1e-9) << "a square stays a square";
}

TEST(Camera, AnotherWindowSizeDoesNotDistort) {
    Camera camera({800, 600}, {100, 80});
    camera.resize({300, 900});
    EXPECT_NEAR(camera.scale(), 300 / 100.0 / Camera::margin, 1e-9) << "still shows the whole box";
    camera.zoom(2.0, {150, 450});
    const double scale = camera.scale();
    camera.resize({700, 200});
    EXPECT_EQ(camera.scale(), scale) << "keeps what the user has chosen";
    camera.resize({300, 900});
    EXPECT_EQ(camera.to_pixel(camera.centre()), (Vec2{150, 450}));
    camera.resize({0, 0});  // a minimised window
    camera.fit();
    EXPECT_GT(camera.scale(), 0);
}

TEST(Camera, ZoomKeepsThePointUnderTheMouse) {
    Camera camera({800, 600}, {100, 80});
    const Vec2 mouse{250, 400};
    const Vec2 before = camera.to_world(mouse);
    camera.zoom(1.2, mouse);
    camera.zoom(1.2, mouse);
    const Vec2 after = camera.to_world(mouse);
    EXPECT_NEAR(after.x, before.x, 1e-9);
    EXPECT_NEAR(after.y, before.y, 1e-9);
    for (int i = 0; i < 1000; ++i) camera.zoom(1.2, mouse);
    EXPECT_LT(camera.scale(), 1e5);
    for (int i = 0; i < 1000; ++i) camera.zoom(1 / 1.2, mouse);
    EXPECT_GT(camera.scale(), 0.1);
}

TEST(Camera, DragMovesTheBoxWithTheMouse) {
    Camera camera({800, 600}, {100, 80});
    const Vec2 grabbed = camera.to_world({400, 300});
    camera.drag({50, -20});
    const Vec2 now = camera.to_pixel(grabbed);
    EXPECT_NEAR(now.x, 450, 1e-9);
    EXPECT_NEAR(now.y, 280, 1e-9);
    camera.drag({1e9, 1e9});
    EXPECT_EQ(camera.centre(), (Vec2{0, 0})) << "the box cannot be lost";
}

/// Ten seconds on a machine that computes everything in time.
int frames_in_ten_seconds(Pacer& pacer, double pictures_per_second, double speed) {
    int frames = 0;
    for (int i = 0; i < 10 * pictures_per_second; ++i) {
        const int due = pacer.frames_due(1 / pictures_per_second, speed);
        pacer.carried_out(due);
        frames += due;
    }
    return frames;
}

TEST(Pacer, SimulatedTimeFollowsTheClockForAnyPictureRateAndSpeed) {
    for (const double pictures_per_second : {25.0, 60.0, 144.0, 1000.0}) {
        for (const double speed : {0.0625, 0.25, 1.0, 2.0, 8.0}) {
            Pacer pacer(1.0 / 60);
            EXPECT_NEAR(frames_in_ten_seconds(pacer, pictures_per_second, speed), 600 * speed, 1)
                << pictures_per_second << " pictures per second, speed " << speed;
            EXPECT_FALSE(pacer.behind()) << pictures_per_second << " pictures per second, speed " << speed;
        }
    }
}

TEST(Pacer, ALongPauseIsNotCaughtUp) {
    Pacer pacer(1.0 / 60, 4);
    EXPECT_EQ(pacer.frames_due(3600, 1.0), 4);
    EXPECT_LE(pacer.frames_due(1.0 / 60, 1.0), 2);
    EXPECT_EQ(pacer.frames_due(-1, 1.0), 0);
}

TEST(Pacer, ReportsASlowMachine) {
    Pacer pacer(1.0 / 60, 4);
    for (int i = 0; i < 20; ++i) pacer.carried_out(pacer.frames_due(0.2, 1.0));  // 12 are due, 4 are allowed
    EXPECT_TRUE(pacer.behind());
    EXPECT_NEAR(pacer.achieved(), 1.0 / 3, 0.02);
    for (int i = 0; i < 20; ++i) {
        EXPECT_EQ(pacer.frames_due(0.2, 1.0), 4);
        pacer.carried_out(1);  // and only one of them was possible
    }
    EXPECT_NEAR(pacer.achieved(), 1.0 / 12, 0.01);
    pacer.reset();
    EXPECT_FALSE(pacer.behind());
}

TEST(StrokeText, EveryPrintableCharacterHasItsOwnPlace) {
    for (char c = '!'; c <= '~'; ++c) {
        const std::vector<Stroke> strokes = strokes_of(std::string(1, c), 10, 20, 2);
        ASSERT_FALSE(strokes.empty()) << c;
        for (const Stroke& s : strokes) {
            EXPECT_GE(std::min(s.x1, s.x2), 10) << c;
            EXPECT_LE(std::max(s.x1, s.x2), 10 + 2 * glyph_width) << c;
            EXPECT_GE(std::min(s.y1, s.y2), 20) << c;
            EXPECT_LE(std::max(s.y1, s.y2), 20 + 2 * (glyph_height + 1)) << c;
        }
    }
    EXPECT_TRUE(strokes_of(" \n ", 0, 0, 1).empty());
}

TEST(StrokeText, LettersAndDigitsAllLookDifferent) {
    std::vector<std::vector<float>> shapes;
    for (const char c : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")) {
        std::vector<float> shape;
        for (const Stroke& s : strokes_of(std::string(1, c), 0, 0, 1)) {
            shape.insert(shape.end(), {s.x1, s.y1, s.x2, s.y2});
        }
        EXPECT_EQ(std::count(shapes.begin(), shapes.end(), shape), 0) << c;
        shapes.push_back(shape);
    }
}

TEST(StrokeText, MovesOnByOneCharacterAndOneLine) {
    const std::vector<Stroke> text = strokes_of("-\n -", 0, 0, 1);
    ASSERT_EQ(text.size(), 2u);
    EXPECT_EQ(text[1].x1 - text[0].x1, glyph_advance);
    EXPECT_EQ(text[1].y1 - text[0].y1, line_advance);
}

TEST(StrokeText, OutlineSurroundsTheStroke) {
    const std::array<Corner, 4> flat = outline_of({10, 5, 20, 5}, 2);
    EXPECT_FLOAT_EQ(std::min(flat[0].x, flat[1].x), 9);
    EXPECT_FLOAT_EQ(std::max(flat[2].x, flat[3].x), 21);
    EXPECT_FLOAT_EQ(std::abs(flat[0].y - flat[1].y), 2);
    const std::array<Corner, 4> dot_shape = outline_of({3, 3, 3, 3}, 2);
    EXPECT_FLOAT_EQ(std::abs(dot_shape[0].x - dot_shape[2].x), 2);
}

TEST(StrokeText, GetsSmallerInASmallWindowButStaysReadable) {
    EXPECT_FLOAT_EQ(scale_to_fit(600, 300, 1000, 800), 1.0f);
    EXPECT_FLOAT_EQ(scale_to_fit(600, 300, 480, 800), 0.8f);
    EXPECT_FLOAT_EQ(scale_to_fit(600, 300, 1000, 180), 0.6f);
    EXPECT_FLOAT_EQ(scale_to_fit(600, 300, 1, 1), 0.5f);
}

TEST(Palette, StaysInRange) {
    const Rgb first = colour_by_order(0, 100);
    const Rgb again = colour_by_order(100, 100);
    EXPECT_EQ(first.r, again.r);
    EXPECT_EQ(first.b, again.b);
    const Rgb slow = colour_by_speed(0, 50);
    const Rgb fast = colour_by_speed(50, 50);
    const Rgb faster = colour_by_speed(1e9, 50);
    EXPECT_LT(slow.g, fast.g);
    EXPECT_EQ(fast.g, faster.g);
}

}  // namespace
