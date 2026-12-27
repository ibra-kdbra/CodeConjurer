#include "simulation.h"

#include <gtest/gtest.h>

#include <locale>
#include <sstream>

using namespace pong;

namespace {

struct Outcome {
    int status;
    std::string out;
    std::string errors;
};

Outcome play(const std::string& script, std::uint64_t seed = 1, int points = 5) {
    GameSettings settings;
    settings.seed = seed;
    settings.points = points;
    std::ostringstream out;
    std::ostringstream errors;
    const int status = simulate(script, "test", settings, out, errors);
    return {status, out.str(), errors.str()};
}

const std::string kStart = " ball 320.000 240.000 speed 0.000 0.000 left 240.000 right 240.000 score 0 0 waiting\n";

class DecimalComma : public std::numpunct<char> {
protected:
    char do_decimal_point() const override { return ','; }
    char do_thousands_sep() const override { return '.'; }
    std::string do_grouping() const override { return "\3"; }
};

} // namespace

TEST(Simulation, TheStateLine) {
    EXPECT_EQ(play("state\n").out, "time 0.000" + kStart);
    EXPECT_EQ(play("run 1.5\nstate").out, "time 1.500" + kStart);
    EXPECT_EQ(play("run 3600\nstate").out, "time 3600.000" + kStart);
}

TEST(Simulation, SmallPiecesOfTimeAddUp) {
    std::string script;
    for (int i = 0; i < 1000; ++i) {
        script += "run 0.001\n";
    }
    EXPECT_EQ(play(script + "state").out, play("run 1\nstate").out);
}

TEST(Simulation, BlanksCommentsAndLineEndings) {
    const std::string expected = play("right 100\nrun 1\nstate\n").out;
    EXPECT_EQ(play("# a comment\r\n\r\n  right\t100  # here too\r\nrun 1.\r\nstate\r\n").out, expected);
    EXPECT_NE(expected.find("right 100.000"), std::string::npos);
    EXPECT_EQ(play("").status, 0);
    EXPECT_EQ(play("").out, "");
}

TEST(Simulation, PaddlesFollowTheCommands) {
    const Outcome outcome = play("left 480\nright 0\nrun 0.01\nstate\n");
    EXPECT_NE(outcome.out.find("left 450.000 right 30.000"), std::string::npos) << outcome.out;
}

TEST(Simulation, PauseStopsTheTimeOfTheGame) {
    const Outcome outcome = play("serve\nrun 0.25\nstate\npause\nstate\nrun 10\nstate\npause\nstate\n");
    std::istringstream lines(outcome.out);
    std::string before;
    std::string paused;
    std::string later;
    std::string after;
    std::getline(lines, before);
    std::getline(lines, paused);
    std::getline(lines, later);
    std::getline(lines, after);
    EXPECT_EQ(before.substr(before.size() - 5), "rally");
    EXPECT_EQ(paused.substr(paused.size() - 6), "paused");
    EXPECT_EQ(paused, later);
    EXPECT_EQ(before, after);
}

TEST(Simulation, APauseDoesNotChangeTheCourse) {
    // The times are no whole numbers of steps, so a part of a step is always left when the pause begins.
    const auto withPauses = [](const std::string& pause) {
        std::string script = "left 200\nright 250\n";
        for (int i = 0; i < 200; ++i) {
            script += "serve\nrun 0.0107\n" + pause + "state\n";
        }
        return play(script).out;
    };
    const std::string expected = withPauses("");
    EXPECT_NE(expected.find(" rally\n"), std::string::npos);
    EXPECT_EQ(withPauses("pause\nrun 0.0033\npause\n"), expected);
    EXPECT_EQ(withPauses("pause\nrun 1.0021\nrun 0.0007\npause\n"), expected);
}

TEST(Simulation, AFlightCalculatedByHand) {
    // Without a hit the ball flies in a straight line until a wall; after a quarter of a second it is still far away.
    const Outcome outcome = play("serve\nrun 0.25\nstate\n");
    double x = 0;
    double y = 0;
    double vx = 0;
    double vy = 0;
    ASSERT_EQ(std::sscanf(outcome.out.c_str(), "time 0.250 ball %lf %lf speed %lf %lf", &x, &y, &vx, &vy), 4);
    EXPECT_NEAR(x, 320 + vx / 4, 0.001);
    EXPECT_NEAR(y, 240 + vy / 4, 0.001);
    EXPECT_NEAR(vx * vx + vy * vy, 160000, 1);
}

TEST(Simulation, FaultyLinesAreAllReportedAndNothingIsPlayed) {
    const Outcome outcome = play("state\njump\nrun\nrun -1\nrun 3601\nrun 1 2\nrun nan\nrun 1,5\nrun 1e2\nrun .\n"
                                 "right 481\nleft x\nserve now\nState\nrun 1.2.3\nstate\n");
    EXPECT_EQ(outcome.status, 3);
    EXPECT_EQ(outcome.out, "");
    EXPECT_EQ(outcome.errors, "test:2: unknown command \"jump\"\n"
                              "test:3: \"run\" needs one number from 0 to 3600\n"
                              "test:4: \"run\" needs one number from 0 to 3600\n"
                              "test:5: \"run\" needs one number from 0 to 3600\n"
                              "test:6: \"run\" needs one number from 0 to 3600\n"
                              "test:7: \"run\" needs one number from 0 to 3600\n"
                              "test:8: \"run\" needs one number from 0 to 3600\n"
                              "test:9: \"run\" needs one number from 0 to 3600\n"
                              "test:10: \"run\" needs one number from 0 to 3600\n"
                              "test:11: \"right\" needs one number from 0 to 480\n"
                              "test:12: \"left\" needs one number from 0 to 480\n"
                              "test:13: \"serve\" stands alone\n"
                              "test:14: unknown command \"State\"\n"
                              "test:15: \"run\" needs one number from 0 to 3600\n");
}

TEST(Simulation, LimitsOfTheFile) {
    std::string many;
    for (int i = 0; i < 100; ++i) {
        many += "?\n";
    }
    const Outcome outcome = play(many);
    EXPECT_EQ(outcome.status, 3);
    EXPECT_NE(outcome.errors.find("test: 80 more faulty lines\n"), std::string::npos);

    EXPECT_EQ(play(std::string(kLongestScript, '\n')).status, 0);
    const Outcome large = play(std::string(kLongestScript + 1, '\n'));
    EXPECT_EQ(large.status, 1);
    EXPECT_EQ(large.errors, "pong: test is larger than 1 MB\n");
    EXPECT_EQ(play(std::string(500000, '9')).status, 3);
    EXPECT_EQ(play("run " + std::string(500000, '9')).status, 3);
    EXPECT_EQ(play(std::string("run\0 1", 6)).status, 3);
}

TEST(Simulation, SameSeedSameGame) {
    std::string script;
    for (int i = 0; i < 40; ++i) {
        script += "serve\nright " + std::to_string(100 + 7 * i) + "\nrun 0.7\nstate\n";
    }
    EXPECT_EQ(play(script, 42).out, play(script, 42).out);
    EXPECT_NE(play(script, 42).out, play(script, 43).out);
}

TEST(Simulation, TheLanguageOfTheComputerHasNoInfluence) {
    const std::string script = "serve\nright 100.5\nrun 0.3\nstate\nrun 3600\nstate\n";
    const std::string expected = play(script).out;
    const std::locale before = std::locale::global(std::locale(std::locale::classic(), new DecimalComma));
    std::ostringstream probe;
    probe << 1234.5;
    const std::string found = play(script).out;
    const std::string fault = play("run 9999").errors;
    std::locale::global(before);
    ASSERT_EQ(probe.str(), "1.234,5") << "the test itself works";
    EXPECT_EQ(found, expected);
    EXPECT_EQ(fault, "test:1: \"run\" needs one number from 0 to 3600\n");
    EXPECT_NE(expected.find("right 100.500"), std::string::npos);
}

TEST(Simulation, NumbersAreNeverMinusZero) {
    int contacts = 0;
    for (std::uint64_t seed = 0; seed < 10; ++seed) {
        GameSettings settings;
        settings.seed = seed;
        Game game(settings);
        game.pressButton();
        game.pressButton();
        const bool toLeft = game.match().ball().vx < 0;
        const double height = heightAt(game.match().ball(), toLeft ? kLeftLine : kRightLine);
        if (height < kPaddleTop + 1 || height > kPaddleBottom - 1) {
            continue; // the middle of the paddle cannot get there
        }
        // A contact a hair above the middle of the paddle sends the ball up by less than half of the last decimal.
        game.place(toLeft ? Side::Left : Side::Right, height + 1e-5);
        while (game.screen() == Game::Screen::Rally && (game.match().ball().vx < 0) == toLeft) {
            game.step();
        }
        ASSERT_EQ(game.screen(), Game::Screen::Rally);
        ASSERT_LT(game.match().ball().vy, 0);
        ASSERT_GT(game.match().ball().vy, -0.0005);
        EXPECT_NE(describe(game).find(" 0.000 left"), std::string::npos) << describe(game);
        ++contacts;
    }
    EXPECT_GT(contacts, 3);
}

TEST(Simulation, FailingOutput) {
    std::ostringstream out;
    out.setstate(std::ios::badbit);
    std::ostringstream errors;
    EXPECT_EQ(simulate("state\n", "test", GameSettings{}, out, errors), 1);
    EXPECT_NE(errors.str(), "");
}
