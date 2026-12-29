// Recorded runs: the same result again, whatever happens around it, and safe reading of damaged files.
#include <gtest/gtest.h>

#include <cmath>

#include "core/lines.hpp"
#include "core/replay.hpp"
#include "level_texts.hpp"
#include "shapes.hpp"

namespace marble {
namespace {

using testing_shapes::Dice;

Replay record(const Level& level, std::uint32_t seed, int steps, marble::Run& run) {
    Dice dice(seed);
    Replay replay;
    replay.levelName = level.name;
    replay.levelSum = level.sum;
    replay.program = "test";
    Steering steering;
    for (int i = 0; i < steps && run.state() == marble::Run::State::rolling; ++i) {
        if (dice.whole(10) == 0) steering.keys = static_cast<std::uint8_t>(dice.whole(16));
        if (dice.whole(3) == 0) steering.heading = static_cast<std::uint16_t>(steering.heading + dice.whole(900) - 450);
        run.step(steering);
        replay.add(steering);
    }
    if (run.state() == marble::Run::State::goal) replay.result = run.steps();
    return replay;
}

void expectSame(const marble::Run& a, const marble::Run& b) {
    EXPECT_EQ(a.steps(), b.steps());
    EXPECT_EQ(a.state(), b.state());
    EXPECT_EQ(a.marble().at, b.marble().at);  // the same bits
    EXPECT_EQ(a.marble().speed, b.marble().speed);
}

TEST(Replay, GivesTheSameRunAgain) {
    for (const Level& level : {testing_levels::plain(), testing_levels::moving(), allLevels().front(), allLevels().back()}) {
        for (std::uint32_t seed = 1; seed <= 3; ++seed) {
            marble::Run run(level);
            const Replay replay = record(level, seed, 400, run);
            const std::string text = replay.text();
            const Replay read = Replay::read(text);
            EXPECT_EQ(read.text(), text);
            EXPECT_EQ(read.length(), replay.length());
            EXPECT_EQ(read.result, replay.result);
            expectSame(playReplay(read, level), run);
        }
    }
}

// A replay that was calculated once. If its end changes, old replays and records would no longer fit: then the number
// of the replay format has to be raised. The same numbers must come out with every compiler and every optimisation.
TEST(Replay, EndsWhereItAlwaysHasEnded) {
    const Level level = testing_levels::moving();
    marble::Run run(level);
    Dice dice(77);
    Steering steering;
    for (int i = 0; i < 900 && run.state() == marble::Run::State::rolling; ++i) {
        if (i % 15 == 0) steering = {static_cast<std::uint8_t>(dice.whole(16)), static_cast<std::uint16_t>(dice.whole(65536))};
        run.step(steering);
    }
    std::string end;
    for (const double v : {run.marble().at.x, run.marble().at.y, run.marble().at.z, run.marble().speed.x}) end += writeReal(v) + " ";
    EXPECT_EQ(std::to_string(run.steps()) + " " + end, "900 1.5909149430049019 0.050000005 -1.3448777718984182 0.5469784585492387 ");
}

TEST(Replay, TimesAreRoundedToThousandths) {
    EXPECT_EQ(timeText(1234), "0:20.567");
    EXPECT_EQ(timeText(0), "0:00.000");
    EXPECT_EQ(timeText(1), "0:00.017");
    EXPECT_EQ(timeText(60), "0:01.000");
    EXPECT_EQ(timeText(3599), "0:59.983");
    EXPECT_EQ(timeText(3600), "1:00.000");
    EXPECT_EQ(timeText(longestRun), "99:59.999");
    EXPECT_EQ(timeText(longestRun * 100), "99:59.999");
    EXPECT_EQ(clockText(1234), "00:20:34");
    EXPECT_EQ(clockText(longestRun + 5), "99:59:59");
}

int lineOfError(const std::string& text) {
    try {
        Replay::read(text);
    } catch (const TextError& error) {
        return error.line();
    }
    return -1;
}

const std::string head = "marblemarcher replay 1\nprogram = 1\nlevel = 3\nname = x\nsum = 0011223344556677\nresult = 5\ninputs\n";

TEST(Replay, ReportsTheDamagedLine) {
    EXPECT_EQ(lineOfError(head + "5 w 100\nend\n"), -1);
    EXPECT_EQ(lineOfError(head + "5 w 100\nend\nanything after the end"), -1);
    EXPECT_EQ(lineOfError(""), 1);
    EXPECT_EQ(lineOfError("marblemarcher replay 2\n"), 1);
    EXPECT_EQ(lineOfError("something else\n"), 1);
    EXPECT_EQ(lineOfError(head + "5 w 100\n"), 9);                     // no end
    EXPECT_EQ(lineOfError(head + "5 w 100\n5 x 100\nend\n"), 9);       // no such key
    EXPECT_EQ(lineOfError(head + "5 ww 100\nend\n"), 8);
    EXPECT_EQ(lineOfError(head + "5 w 65536\nend\n"), 8);
    EXPECT_EQ(lineOfError(head + "5 w -1\nend\n"), 8);
    EXPECT_EQ(lineOfError(head + "0 w 1\nend\n"), 8);
    EXPECT_EQ(lineOfError(head + "-5 w 1\nend\n"), 8);
    EXPECT_EQ(lineOfError(head + "5 w\nend\n"), 8);
    EXPECT_EQ(lineOfError(head + "5 w 1 1\nend\n"), 8);
    EXPECT_EQ(lineOfError(head + "\nend\n"), 8);
    // A claim that is too long is refused before anything is calculated, one stretch or many.
    EXPECT_EQ(lineOfError(head + "360001 w 1\nend\n"), 8);
    EXPECT_EQ(lineOfError(head + "9223372036854775807 w 1\nend\n"), 8);
    EXPECT_EQ(lineOfError(head + "360000 w 1\n1 w 1\nend\n"), 9);
    EXPECT_EQ(lineOfError(head + "360000 w 1\nend\n"), -1);
    const auto changed = [](const std::string& from, const std::string& to) {
        std::string text = head + "5 w 100\nend\n";
        return text.replace(text.find(from), from.size(), to);
    };
    EXPECT_EQ(lineOfError(changed("level = 3", "level = 201")), 3);
    EXPECT_EQ(lineOfError(changed("level = 3", "level = x")), 3);
    EXPECT_EQ(lineOfError(changed("level = 3\n", "")), 6);
    EXPECT_EQ(lineOfError(changed("result = 5", "result = 0")), 6);
    EXPECT_EQ(lineOfError(changed("result = 5", "colour = 5")), 6);
    EXPECT_EQ(lineOfError(changed("result = 5", "result = not finished")), -1);
}

TEST(Replay, AThousandDamagedFilesDoNoHarm) {
    const Level level = testing_levels::plain();
    marble::Run run(level);
    const std::string good = record(level, 5, 300, run).text();
    Dice dice(13);
    int usable = 0;
    for (int i = 0; i < 1000; ++i) {
        std::string text = good;
        for (int k = dice.whole(5); k >= 0; --k) {
            const auto at = static_cast<std::size_t>(dice.whole(static_cast<int>(text.size())));
            switch (dice.whole(4)) {
                case 0: text[at] = static_cast<char>(dice.whole(256)); break;
                case 1: text.erase(at, static_cast<std::size_t>(dice.whole(40))); break;
                case 2: text.resize(at); break;
                default: text.insert(at, std::string(static_cast<std::size_t>(dice.whole(30)), static_cast<char>('0' + dice.whole(10))));
            }
            if (text.empty()) break;
        }
        try {
            const Replay replay = Replay::read(text);
            ++usable;
            if (replay.length() < 3000) {
                EXPECT_TRUE(finite(playReplay(replay, level).marble().at));
            }
        } catch (const TextError& error) {
            EXPECT_GE(error.line(), 1);
        }
    }
    EXPECT_GT(usable, 20);
    EXPECT_LT(usable, 980);
}

TEST(Replay, StretchesAreSummedUp) {
    Replay replay;
    for (int i = 0; i < 1000; ++i) replay.add({Steering::ahead, 5});
    replay.add({0, 5}, 7);
    replay.add({0, 5}, 0);
    replay.add({0, 5}, -3);
    ASSERT_EQ(replay.stretches().size(), 2u);
    EXPECT_EQ(replay.length(), 1007);
    Replay::Reader reader(replay);
    int count = 0;
    while (const auto steering = reader.next()) {
        EXPECT_EQ(steering->keys, count < 1000 ? Steering::ahead : 0);
        ++count;
    }
    EXPECT_EQ(count, 1007);
}

}  // namespace
}  // namespace marble
