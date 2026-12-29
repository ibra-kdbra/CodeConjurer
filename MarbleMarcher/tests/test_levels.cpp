// The levels of the game and the text format of levels.
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <set>

#include "core/audit.hpp"
#include "core/lines.hpp"
#include "core/replay.hpp"
#include "folder.hpp"
#include "level_texts.hpp"
#include "shapes.hpp"

namespace marble {
namespace {

using testing_levels::plainText;

std::string runPath(std::size_t number) {
    return std::string(MARBLE_RUNS) + "/level-" + (number < 10 ? "0" : "") + std::to_string(number) + ".replay";
}

TEST(Levels, ThereIsEnoughVariety) {
    const std::vector<Level>& levels = allLevels();
    EXPECT_GE(levels.size(), 24u);
    EXPECT_LE(levels.size(), 200u);
    std::set<std::string> names, kinds, sums;
    int planets = 0, moving = 0;
    real smallest = 1e9, largest = 0;
    for (const Level& level : levels) {
        names.insert(level.name);
        kinds.insert(level.kind);
        sums.insert(level.sum);
        planets += level.planet;
        moving += level.shape.moves();
        smallest = min(smallest, level.radius);
        largest = max(largest, level.radius);
        EXPECT_GT(level.medals[0], 0) << level.name;
        EXPECT_LE(level.name.size(), 22u) << level.name;
    }
    EXPECT_EQ(names.size(), levels.size());
    EXPECT_EQ(sums.size(), levels.size());
    EXPECT_GE(kinds.size(), 5u);
    EXPECT_GE(planets, 3);
    EXPECT_GE(moving, 5);
    EXPECT_GE(largest / smallest, 7);
}

class EveryLevel : public ::testing::TestWithParam<std::size_t> {};

// Start, flag and distance function are good, and the author's run reaches the flag.
TEST_P(EveryLevel, IsPossible) {
    const Level& level = allLevels()[GetParam()];
    const Replay run = Replay::readFile(runPath(GetParam() + 1));
    EXPECT_EQ(run.levelNumber, static_cast<int>(GetParam()) + 1);
    ASSERT_TRUE(run.result.has_value());
    EXPECT_LE(*run.result, level.medals[0]) << "the gold medal is out of reach";
    AuditSize size;
    size.points = 3000;
    size.moments = 6;
    for (const std::string& problem : auditLevel(level, &run, size)) ADD_FAILURE() << level.name << ": " << problem;
}

TEST_P(EveryLevel, IsTheSameAfterWritingAndReading) {
    const Level& level = allLevels()[GetParam()];
    const std::string text = writeLevel(level);
    const Level again = readLevel(text);
    EXPECT_EQ(again.sum, level.sum);
    EXPECT_EQ(writeLevel(again), text);
}

INSTANTIATE_TEST_SUITE_P(All, EveryLevel, ::testing::Range<std::size_t>(0, allLevels().size()),
                         [](const auto& info) { return "Level" + std::to_string(info.param + 1); });

// ---------------------------------------------------------------------------------- the check finds bad levels

std::string changed(const std::string& from, const std::string& to) {
    std::string text = plainText;
    text.replace(text.find(from), from.size(), to);
    return text;
}

TEST(Audit, AcceptsAPlainLevel) { EXPECT_TRUE(auditLevel(readLevel(plainText), nullptr).empty()); }

TEST(Audit, FindsBadLevels) {
    const auto complains = [](const std::string& text, const std::string& about) {
        const std::vector<std::string> problems = auditLevel(readLevel(text), nullptr);
        for (const std::string& problem : problems) {
            if (problem.find(about) != std::string::npos) return true;
        }
        return false;
    };
    EXPECT_TRUE(complains(changed("start = 1 0.05 1", "start = 1 0.02 1"), "start is not free"));
    EXPECT_TRUE(complains(changed("start = 1 0.05 1", "start = 1 1 1"), "rest near the start"));
    EXPECT_TRUE(complains(changed("start = 1 0.05 1", "start = 4 0.05 1"), "does not stay"));
    EXPECT_TRUE(complains(changed("start = 1 0.05 1", "start = 1 0.05 0"), "without the player"));
    EXPECT_TRUE(complains(changed("flag = 1 0 0", "flag = 1 -5 0"), "no room"));
}

TEST(Audit, FindsRunsThatDoNotFit) {
    const Level level = readLevel(plainText);
    Replay run;
    run.levelSum = level.sum;
    run.add({Steering::ahead, 0}, 600);
    const marble::Run end = playReplay(run, level);
    ASSERT_EQ(end.state(), marble::Run::State::goal);
    run.result = end.steps();
    EXPECT_TRUE(auditLevel(level, &run).empty());
    run.result = end.steps() + 1;
    EXPECT_EQ(auditLevel(level, &run).size(), 1u);
    run.levelSum = "0123456789abcdef";
    EXPECT_EQ(auditLevel(level, &run).size(), 1u);
    Replay lazy;
    lazy.levelSum = level.sum;
    lazy.add({0, 0}, 100);
    EXPECT_EQ(auditLevel(level, &lazy).size(), 1u);
}

// A surface that promises too much.
TEST(Audit, FindsADishonestDistance) {
    class Liar : public testing_shapes::Ball {
    public:
        real clearance(const vec3& p) const override { return Ball::clearance(p) * 1.05; }
    };
    EXPECT_GT(distanceExcess(Liar(), {0, 0, 0}, 3, 2000, 1), 0.01);
    EXPECT_LT(distanceExcess(testing_shapes::Ball(), {0, 0, 0}, 3, 2000, 1), 1e-9);
}

// ----------------------------------------------------------------------------------------------- level texts

int lineOfError(const std::string& text, std::string* what = nullptr) {
    try {
        readLevel(text);
    } catch (const TextError& error) {
        if (what != nullptr) *what = error.what();
        return error.line();
    }
    return -1;
}

TEST(LevelText, ReportsTheLineOfAProblem) {
    EXPECT_EQ(lineOfError(plainText), -1);
    std::string what;
    EXPECT_EQ(lineOfError(changed("radius = 0.05", "radius = zero"), &what), 12);
    EXPECT_EQ(lineOfError(changed("radius = 0.05", "radius = 0"), &what), 12);
    EXPECT_NE(what.find("between 0.001 and 10"), std::string::npos) << what;
    EXPECT_EQ(lineOfError(changed("radius = 0.05", "radius = nan")), 12);
    EXPECT_EQ(lineOfError(changed("radius = 0.05", "radius = inf")), 12);
    EXPECT_EQ(lineOfError(changed("radius = 0.05", "radius = 1e999")), 12);
    EXPECT_EQ(lineOfError(changed("radius = 0.05", "radius = 0.05 1")), 12);
    EXPECT_EQ(lineOfError(changed("radius = 0.05", "radius =")), 12);
    EXPECT_EQ(lineOfError(changed("radius = 0.05", "radius 0.05")), 12);
    EXPECT_EQ(lineOfError(changed("radius = 0.05", "colour = red"), &what), 12);
    EXPECT_NE(what.find("unknown key 'colour'"), std::string::npos) << what;
    EXPECT_EQ(lineOfError(changed("radius = 0.05", "scale = 2"), &what), 12);
    EXPECT_NE(what.find("twice"), std::string::npos) << what;
    EXPECT_EQ(lineOfError(changed("rounds = 0", "rounds = 2.5")), 4);
    EXPECT_EQ(lineOfError(changed("rounds = 0", "rounds = 25")), 4);
    EXPECT_EQ(lineOfError(changed("rounds = 0", "rounds = -1")), 4);
    EXPECT_EQ(lineOfError(changed("scale = 2", "scale = 1")), 5);
    EXPECT_EQ(lineOfError(changed("symmetry = cube", "symmetry = potato")), 3);
    EXPECT_EQ(lineOfError(changed("symmetry = cube", "symmetry = wheel2")), 3);
    EXPECT_EQ(lineOfError(changed("symmetry = cube", "mirror = 0 0 0 1")), 3);
    EXPECT_EQ(lineOfError(changed("core = table 0 3", "core = table 0")), 10);
    EXPECT_EQ(lineOfError(changed("core = table 0 3", "core = ball -1")), 10);
    EXPECT_EQ(lineOfError(changed("core = table 0 3", "core = heap 1 2")), 10);
    EXPECT_EQ(lineOfError(changed("gravity = down", "gravity = up")), 11);
    EXPECT_EQ(lineOfError(changed("medals = 120 180 300", "medals = 300 180 120")), 17);
    EXPECT_EQ(lineOfError(changed("medals = 120 180 300", "ground = water"), &what), 17);
    EXPECT_NE(what.find("'stone', 'sand', 'grass' or 'snow'"), std::string::npos) << what;
    EXPECT_EQ(lineOfError(changed("medals = 120 180 300", "ground =")), 17);
    EXPECT_EQ(lineOfError(changed("medals = 120 180 300", "layers = 1.5")), 17);
    EXPECT_EQ(lineOfError(changed("medals = 120 180 300", "cracks = -1")), 17);
    EXPECT_EQ(lineOfError(changed("medals = 120 180 300", "polish = shiny")), 17);
    EXPECT_EQ(lineOfError(changed("medals = 120 180 300", "clouds = 2")), 17);
    EXPECT_EQ(lineOfError(changed("medals = 120 180 300", "ground_colour = 1 1")), 17);
    EXPECT_EQ(lineOfError(changed("limit = -1", "limit = 1")), 17);  // the start is below the limit
    std::string nine = plainText;
    for (int i = 0; i < 9; ++i) nine += "mirror = 1 0 0 0\n";
    EXPECT_EQ(lineOfError(nine), 20);  // six of the cube, two more, then one too many
}

TEST(LevelText, NamesWhatIsMissing) {
    for (const char* key : {"name", "rounds", "scale", "shift", "radius", "start", "flag", "limit"}) {
        std::string text = plainText;
        const std::size_t from = ("\n" + text).find(std::string("\n") + key + " = ");
        text.erase(from, text.find('\n', from) - from + 1);
        std::string what;
        EXPECT_GT(lineOfError(text, &what), 0);
        EXPECT_NE(what.find(std::string("'") + key + "' is missing"), std::string::npos) << what;
    }
    EXPECT_GE(lineOfError(""), 0);
}

TEST(LevelText, AcceptsCommentsAndForeignLineEnds) {
    std::string text = "# a level\r\n\r\n";
    for (const char c : std::string(plainText)) text += c == '\n' ? std::string("\r\n") : std::string(1, c);
    EXPECT_EQ(readLevel(text).sum, readLevel(plainText).sum);
}

TEST(LevelText, ColoursDoNotChangeTheCheckSum) {
    const Level plain = readLevel(plainText);
    const Level blue = readLevel(std::string(plainText) + "stone_a = 0 0 1\nsun_height = 12\nground = snow\nlayers = 1\nclouds = 0\n");
    EXPECT_EQ(blue.look.ground, Ground::snow);
    EXPECT_EQ(blue.look.layers, 1);
    EXPECT_EQ(blue.look.clouds, 0);
    EXPECT_EQ(plain.sum, blue.sum);
    EXPECT_NE(plain.sum, readLevel(changed("radius = 0.05", "radius = 0.051")).sum);
    EXPECT_NE(plain.sum, readLevel(changed("flag = 1 0 0", "flag = 1 0 0.001")).sum);
}

TEST(LevelText, DamagedTextsAreRefusedOrUsable) {
    testing_shapes::Dice dice(11);
    const std::string good = writeLevel(testing_levels::moving());
    int usable = 0;
    for (int i = 0; i < 1500; ++i) {
        std::string text = good;
        for (int k = dice.whole(4); k >= 0; --k) {
            const auto at = static_cast<std::size_t>(dice.whole(static_cast<int>(text.size())));
            switch (dice.whole(3)) {
                case 0: text[at] = static_cast<char>(dice.whole(256)); break;
                case 1: text.erase(at, static_cast<std::size_t>(dice.whole(20))); break;
                default: text.insert(at, text.substr(static_cast<std::size_t>(dice.whole(static_cast<int>(text.size()))), 7));
            }
        }
        try {
            const Level level = readLevel(text);
            marble::Run run(level);
            for (int step = 0; step < 5; ++step) run.step({Steering::ahead, 0});
            EXPECT_TRUE(finite(run.marble().at)) << text;
            ++usable;
        } catch (const TextError&) {
        }
    }
    EXPECT_GT(usable, 15);
    EXPECT_LT(usable, 1450);
}

TEST(Lines, HugeFilesAreNotReadAsAWhole) {
    const testing_files::Folder folder;
    testing_files::write(folder / "big", std::string(100000, 'x'));
    EXPECT_THROW(readWholeFile(folder / "big", 99999), TextError);
    EXPECT_EQ(readWholeFile(folder / "big", 100000).size(), 100000u);
    EXPECT_THROW(readWholeFile("/dev/zero", 100000), TextError);
    EXPECT_THROW(readWholeFile(folder.path(), 100000), TextError);
    EXPECT_THROW(readWholeFile(folder / "missing", 100000), TextError);
}

TEST(Lines, NumbersAreReadCompletely) {
    EXPECT_EQ(readReal("1.5"), 1.5);
    EXPECT_EQ(readReal("-2e-3"), -2e-3);
    for (const char* bad : {"", " ", "1.5x", "1,5", "nan", "inf", "-inf", "1e999", "0x10", "+-1", "--1"}) {
        EXPECT_FALSE(readReal(bad).has_value()) << bad;
    }
    EXPECT_EQ(readWhole("9223372036854775807"), 9223372036854775807);
    for (const char* bad : {"9223372036854775808", "", "1.0", "1 2", "a"}) EXPECT_FALSE(readWhole(bad).has_value()) << bad;
    testing_shapes::Dice dice(12);
    for (int i = 0; i < 2000; ++i) {
        const double value = dice.between(-1, 1) * std::pow(10.0, dice.whole(30) - 15);
        ASSERT_EQ(readReal(writeReal(value)), value);
    }
}

}  // namespace
}  // namespace marble
