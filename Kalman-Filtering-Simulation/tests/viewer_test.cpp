// The viewer without its window.

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <tuple>
#include <vector>

#include "keyboard.hpp"
#include "pacer.hpp"
#include "painting.hpp"
#include "session.hpp"
#include "support.hpp"

using namespace kfs;
using namespace kfs::viewer;

namespace {

TEST(Pacer, SimulatedTimeFollowsTheClockForAnyPictureRate) {
    for (const double pictures_per_second : {12.0, 25.0, 60.0, 144.0, 1000.0}) {
        for (const double speed : {1.0, 7.0}) {
            Pacer pacer;
            int steps = 0;
            for (int i = 0; i < 20 * pictures_per_second; ++i) steps += pacer.steps_due(1 / pictures_per_second, speed, 0.1);
            EXPECT_NEAR(steps, 200 * speed, 1) << pictures_per_second;
        }
    }
}

TEST(Pacer, ALongPauseIsNotCaughtUp) {
    Pacer pacer;
    EXPECT_EQ(pacer.steps_due(3600, 1, 0.05), 2) << "at most 0.1 s of real time";
    EXPECT_EQ(pacer.steps_due(-5, 1, 0.05), 0);
    EXPECT_EQ(pacer.steps_due(3600, 50, 1e-6), Pacer::most_steps);
    EXPECT_LE(pacer.steps_due(0.001, 1, 0.1), 1);
}

TEST(StrokeFont, EveryPrintableCharacterHasItsOwnPlace) {
    for (char c = '!'; c <= '~'; ++c) {
        const std::vector<Stroke> strokes = strokes_of(std::string(1, c), {10, 20}, 2);
        ASSERT_FALSE(strokes.empty()) << c;
        for (const Stroke& s : strokes) {
            for (const Point p : {s.from, s.to}) {
                EXPECT_GE(p.x, 10) << c;
                EXPECT_LE(p.x, 10 + 2 * glyph_width) << c;
                EXPECT_GE(p.y, 20) << c;
                EXPECT_LE(p.y, 20 + 2 * (glyph_height + 1)) << c;
            }
        }
    }
    EXPECT_TRUE(strokes_of(" \n ", {0, 0}, 1).empty());
    EXPECT_EQ(visible_length("K\xC3\xB6ln"), 4u);
    EXPECT_EQ(strokes_of("\xC3\xB6", {0, 0}, 1).size(), 4u) << "one box for one unknown character";
}

TEST(StrokeFont, CharactersInUseLookDifferent) {
    const std::string all = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+-/[].,:";
    for (std::size_t i = 0; i < all.size(); ++i) {
        for (std::size_t k = i + 1; k < all.size(); ++k) {
            const auto shape = [&](std::size_t n) {
                std::vector<double> numbers;
                for (const Stroke& s : strokes_of(all.substr(n, 1), {0, 0}, 1)) {
                    numbers.insert(numbers.end(), {s.from.x, s.from.y, s.to.x, s.to.y});
                }
                return numbers;
            };
            EXPECT_NE(shape(i), shape(k)) << all[i] << all[k];
        }
    }
}

double area(const Corner& a, const Corner& b, const Corner& c) {
    return 0.5 * std::abs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y));
}

double painted_area(const Painting& painting) {
    double sum = 0.0;
    for (std::size_t i = 0; i + 2 < painting.corners().size(); i += 3) {
        sum += area(painting.corners()[i], painting.corners()[i + 1], painting.corners()[i + 2]);
    }
    return sum;
}

TEST(Painting, ShapesCoverTheAreaTheyShould) {
    Painting line;
    line.line({0, 0}, {30, 40}, 2, {});
    EXPECT_NEAR(painted_area(line), (50 + 2) * 2, 1e-3) << "half a thickness longer at both ends";
    Painting dot;
    dot.line({5, 5}, {5, 5}, 2, {});
    EXPECT_NEAR(painted_area(dot), 4, 1e-6);
    Painting rectangle;
    rectangle.rectangle({1, 2}, 10, 5, {});
    EXPECT_NEAR(painted_area(rectangle), 50, 1e-6);
    Painting disc;
    disc.disc({0, 0}, 50, {});
    EXPECT_NEAR(painted_area(disc), 7854, 100);
}

TEST(Painting, EllipseIsTurnedByItsAngle) {
    Painting painting;
    painting.ellipse({100, 100}, 60, 10, 0.5, 1, {});
    double farthest = 0.0;
    Corner tip;
    for (const Corner& c : painting.corners()) {
        const double distance = std::hypot(c.x - 100, c.y - 100);
        if (distance > farthest) {
            farthest = distance;
            tip = c;
        }
    }
    EXPECT_NEAR(farthest, 60, 1.5);
    EXPECT_NEAR(std::tan(0.5), (tip.y - 100) / (tip.x - 100), 0.05);
}

class Sessions : public testing::Test {
protected:
    Session session_{test::builtin("turns"), {}};
};

TEST_F(Sessions, NumbersChooseTheBuiltinScenarios) {
    for (std::size_t i = 0; i < 10; ++i) {
        session_.choose_scenario(i);
        const Scenario expected = parse_scenario(builtin_scenarios()[i].text, "x");
        EXPECT_EQ(session_.simulation().scenario().name, expected.name);
        EXPECT_EQ(session_.simulation().steps_done(), 0);
    }
}

TEST_F(Sessions, TimeFollowsTheClockAndTheSpeed) {
    for (int i = 0; i < 300; ++i) session_.tick(1.0 / 30);
    EXPECT_NEAR(session_.simulation().now().time, 10.0, 0.11);
    session_.apply(Command::faster);
    session_.apply(Command::faster);
    EXPECT_EQ(session_.speed(), 3);
    for (int i = 0; i < 300; ++i) session_.tick(1.0 / 30);
    EXPECT_NEAR(session_.simulation().now().time, 40.0, 0.11);
    for (int i = 0; i < 5; ++i) session_.apply(Command::slower);
    EXPECT_EQ(session_.speed(), 1) << "never below real time";
    for (int i = 0; i < 200; ++i) session_.apply(Command::faster);
    EXPECT_EQ(session_.speed(), Session::fastest);
}

TEST_F(Sessions, PauseSingleStepAndRestart) {
    session_.tick(0.1);
    session_.apply(Command::toggle_pause);
    const long long steps = session_.simulation().steps_done();
    for (int i = 0; i < 50; ++i) session_.tick(0.1);
    EXPECT_EQ(session_.simulation().steps_done(), steps);
    session_.apply(Command::single_step);
    EXPECT_EQ(session_.simulation().steps_done(), steps + 1);
    session_.apply(Command::toggle_pause);
    session_.apply(Command::single_step);
    EXPECT_EQ(session_.simulation().steps_done(), steps + 1) << "only while paused";
    session_.apply(Command::restart);
    EXPECT_EQ(session_.simulation().steps_done(), 0);
}

TEST_F(Sessions, FilterKeyGoesThroughAllFiltersAndStartsAnew) {
    session_.tick(0.1);
    session_.apply(Command::next_filter);
    EXPECT_EQ(session_.simulation().options().filter, FilterKind::unscented);
    EXPECT_EQ(session_.simulation().steps_done(), 0);
    session_.apply(Command::next_filter);
    EXPECT_EQ(session_.simulation().options().filter, FilterKind::linear);
    session_.apply(Command::next_filter);
    EXPECT_EQ(session_.simulation().options().filter, FilterKind::extended);
}

TEST_F(Sessions, ZoomHasLimits) {
    const double start = session_.scale();
    session_.apply(Command::zoom_in);
    EXPECT_NEAR(session_.scale(), start * Session::zoom_step, 1e-9);
    session_.apply(Command::zoom_out);
    EXPECT_NEAR(session_.scale(), start, 1e-9);
    session_.zoom(1000);
    EXPECT_EQ(session_.scale(), Session::largest_scale);
    session_.zoom(-1000);
    EXPECT_EQ(session_.scale(), Session::smallest_scale);
}

TEST_F(Sessions, ShowsTheSameRunAsTheLibrary) {
    Simulation direct(test::builtin("turns"), {});
    for (int i = 0; i < 200; ++i) {
        session_.step();
        direct.step();
    }
    EXPECT_EQ(session_.simulation().now().estimate->x, direct.now().estimate->x);
    EXPECT_EQ(*session_.simulation().now().nees, *direct.now().nees);
}

TEST_F(Sessions, EveryPictureIsFiniteAtEveryZoomAndSize) {
    for (const std::size_t scenario : {0u, 3u, 8u, 9u}) {
        session_.choose_scenario(scenario);
        for (int i = 0; i < 1500; ++i) {
            session_.step();
            if (i % 250 != 0) continue;
            for (const double zoom : {-100.0, 5.0, 100.0}) {
                session_.zoom(zoom);
                for (const auto& [width, height] : {std::pair(1280.0, 800.0), std::pair(480.0, 360.0), std::pair(1.0, 1.0)}) {
                    Painting painting;
                    session_.paint(painting, width, height);
                    ASSERT_GT(painting.corners().size(), 100u);
                    ASSERT_EQ(painting.corners().size() % 3, 0u);
                    ASSERT_LT(painting.corners().size(), 3'000'000u);
                    for (const Corner& c : painting.corners()) {
                        ASSERT_LT(std::abs(c.x), 3e5f);
                        ASSERT_LT(std::abs(c.y), 3e5f);
                    }
                }
            }
        }
    }
}

TEST_F(Sessions, TextsNeverCoverEachOther) {
    session_.choose_scenario(9);
    session_.apply(Command::toggle_pause);
    for (const bool help : {true, false}) {
        ASSERT_EQ(session_.help_shown(), help);
        for (const auto& [width, height, least] :
             {std::tuple(1280.0, 800.0, 5u), std::tuple(1000.0, 700.0, 5u), std::tuple(800.0, 600.0, 3u),
              std::tuple(640.0, 480.0, 1u), std::tuple(480.0, 360.0, 1u), std::tuple(1920.0, 400.0, 3u)}) {
            Painting painting;
            session_.paint(painting, width, height);
            // The plates behind the texts are the only half transparent rectangles of this size.
            struct Plate {
                float left, top, right, bottom;
            };
            std::vector<Plate> plates;
            const auto& corners = painting.corners();
            for (std::size_t i = 0; i + 5 < corners.size(); i += 3) {
                const Corner &a = corners[i], &b = corners[i + 4];
                if (a.colour.a == 225 && a.y == corners[i + 1].y && a.x == corners[i + 2].x && b.x > a.x + 40) {
                    plates.push_back({a.x, a.y, b.x, b.y});
                }
            }
            EXPECT_GE(plates.size(), least) << width << ' ' << help;
            for (std::size_t i = 0; i < plates.size(); ++i) {
                for (std::size_t k = 0; k < i; ++k) {
                    const Plate &p = plates[i], &q = plates[k];
                    EXPECT_FALSE(p.left < q.right && q.left < p.right && p.top < q.bottom && q.top < p.bottom)
                        << width << " x " << height << ", help " << help << ": " << k << " and " << i;
                }
            }
        }
        session_.apply(Command::toggle_help);
    }
}

TEST_F(Sessions, HelpCanBeHidden) {
    Painting with, without;
    session_.paint(with, 1280, 800);
    session_.apply(Command::toggle_help);
    EXPECT_FALSE(session_.help_shown());
    session_.paint(without, 1280, 800);
    EXPECT_GT(with.corners().size(), without.corners().size() + 1000);
}

TEST(Session, AFailedFilterStopsTheRunButNotTheProgram) {
    Scenario s = test::builtin("straight");
    s.filter.start_sd = FilterSettings::StartDeviation{std::nan(""), 1, 1};
    Session session(s, {});
    for (int i = 0; i < 50; ++i) session.step();
    ASSERT_TRUE(session.failure());
    EXPECT_NE(session.title().find("failed"), std::string::npos);
    Painting painting;
    session.paint(painting, 800, 600);
    for (const Corner& c : painting.corners()) ASSERT_TRUE(std::isfinite(c.x) && std::isfinite(c.y));
    session.choose_scenario(0);
    for (int i = 0; i < 50; ++i) session.step();
    EXPECT_FALSE(session.failure());
}

TEST(Session, FinishedRunsStayFinished) {
    Scenario s = test::builtin("straight");
    s.duration_s = 1;
    Session session(s, {});
    for (int i = 0; i < 100; ++i) session.tick(0.1);
    EXPECT_EQ(session.simulation().steps_done(), 10);
    EXPECT_NE(session.title().find("finished"), std::string::npos);
}

TEST(Keyboard, CharactersWorkWhereverTheKeyboardHasThem) {
    Session session(test::builtin("turns"), {});
    typed("]", false, session);
    typed("]", true, session);
    EXPECT_EQ(session.speed(), 3);
    typed("[", false, session);
    EXPECT_LT(session.speed(), 3);
    const double scale = session.scale();
    typed("+", false, session);
    typed("=", false, session);
    EXPECT_GT(session.scale(), scale);
    typed("--", false, session);
    EXPECT_NEAR(session.scale(), scale, 1e-9);
    EXPECT_EQ(session.simulation().scenario().name, test::builtin("turns").name) << "no scenario chosen on the way";
}

TEST(Keyboard, DigitsChooseTheBuiltInScenarios) {
    Session session(test::builtin("turns"), {});
    const auto& all = builtin_scenarios();
    for (std::size_t i = 0; i < 10; ++i) {
        typed(std::string(1, "1234567890"[i]), false, session);
        EXPECT_EQ(session.simulation().scenario().name, test::builtin(std::string(all[i].name)).name);
    }
    typed("1", true, session);
    typed("\xc3\xa9", false, session);  // an e with an accent
    typed("", false, session);
    EXPECT_EQ(session.simulation().scenario().name, test::builtin(std::string(all[9].name)).name);
}

TEST(Keyboard, AHeldKeyPausesOnlyOnceButStepsOnAndOn) {
    Session session(test::builtin("turns"), {});
    pressed(' ', false, session);
    pressed(' ', true, session);
    EXPECT_TRUE(session.paused());
    const auto before = session.simulation().steps_done();
    pressed('n', false, session);
    pressed('n', true, session);
    EXPECT_EQ(session.simulation().steps_done(), before + 2);
    pressed('h', false, session);
    pressed('h', true, session);
    EXPECT_FALSE(session.help_shown());
    pressed('r', true, session);
    EXPECT_EQ(session.simulation().steps_done(), before + 2);
    pressed('r', false, session);
    EXPECT_EQ(session.simulation().steps_done(), 0);
    pressed('x', false, session);
}

}  // namespace
