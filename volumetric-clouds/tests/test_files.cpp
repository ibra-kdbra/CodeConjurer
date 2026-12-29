// Presets, settings, history, flying, the choice of the resolution and the work in the background.
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <clocale>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include "common.hpp"
#include "flight.hpp"
#include "history.hpp"
#include "presets.hpp"
#include "quality.hpp"
#include "supply.hpp"

using namespace nimbus;
using namespace nimbus::test;

namespace {

Settings parse(const std::string& text, std::vector<std::string>& warnings) {
    std::istringstream in(text);
    return readSettings(in, "x.preset", warnings);
}

struct Comma : std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
    std::string do_grouping() const override { return "\3"; }
};

TEST(Presets, RandomSetsComeBackUnchanged) {
    // A language with a decimal comma, from the system if it is there.
    std::setlocale(LC_ALL, "de_DE.UTF-8");
    const std::locale old = std::locale::global(std::locale(std::locale::classic(), new Comma));
    std::mt19937 random(3);
    std::vector<std::string> warnings;
    for (int i = 0; i < 1000; ++i) {
        Settings s = randomSettings(random);
        if (i % 7 == 0) s.terrainFile = "/a b/#1.pgm";
        ASSERT_EQ(parse(writeSettings(s), warnings), s) << i;
    }
    EXPECT_TRUE(warnings.empty());
    std::locale::global(old);
    std::setlocale(LC_ALL, "C");
}

TEST(Presets, ErrorsNameLineAndKey) {
    std::vector<std::string> warnings;
    for (const char* bad : {"cloud.density = abc", "cloud.density = nan", "cloud.density = inf", "cloud.density = 1e999", "cloud.density = 11", "cloud.density = 1,5",
                            "shape.r.fine = 0", "shape.r.fine = 65", "shape.r.fine = 2.5"}) {
        try {
            parse(std::string("version = 1\n") + bad + "\n", warnings);
            FAIL() << bad;
        } catch (const FileError& error) {
            const std::string what = error.what();
            EXPECT_NE(what.find("x.preset:2:"), std::string::npos) << what;
            EXPECT_NE(what.find(std::string(bad).substr(0, std::string(bad).find(' '))), std::string::npos) << what;
        }
    }
    for (const std::string& bad : {std::string(), std::string("# only\n"), std::string("cloud.density = 1\n"), std::string("version = 2\n"), std::string("version = 1\nnonsense\n"),
                                   std::string("version = 1\ntime = 1\ntime = 2\n"), std::string(100000, 'x'), std::string("\0\1\2", 3)})
        EXPECT_THROW(parse(bad, warnings), FileError) << bad.substr(0, 30);
    EXPECT_TRUE(warnings.empty());
    EXPECT_EQ(parse("version = 1\nnew.key = 3\ncloud.density = 2 # more\n", warnings)[Id::Density], 2);
    ASSERT_EQ(warnings.size(), 1u);
    EXPECT_NE(warnings[0].find("new.key"), std::string::npos);
}

TEST(Presets, SavingKeepsTheOldFileIfItFails) {
    const std::string folder = testing::TempDir() + "save";
    std::filesystem::remove_all(folder);
    const std::string path = folder + "/deeper/last.preset";
    Settings s;
    s.set(Id::Density, 2);
    saveLastSettings(path, s);
    std::vector<std::string> warnings;
    EXPECT_EQ(readSettingsFile(path, warnings), s);
    // Below a file there is no folder, also for the administrator.
    EXPECT_THROW(saveLastSettings(path + "/more/last.preset", s), FileError);
    EXPECT_THROW(replaceFile("/dev/full", "x"), FileError);
    EXPECT_THROW(readSettingsFile(folder, warnings), FileError);
    EXPECT_EQ(readSettingsFile(path, warnings), s);
}

TEST(Presets, PlaceOfTheLastSettings) {
    const char* home = std::getenv("HOME");
    const std::string oldHome = home ? home : "";
    const char* config = std::getenv("XDG_CONFIG_HOME");
    const std::string oldConfig = config ? config : "";
    std::string problem;
    setenv("XDG_CONFIG_HOME", "/c", 1);
    EXPECT_EQ(lastSettingsPath(problem), "/c/volumetric-clouds/last.preset");
    setenv("XDG_CONFIG_HOME", "relative", 1);
    setenv("HOME", "/h", 1);
    EXPECT_EQ(lastSettingsPath(problem), "/h/.config/volumetric-clouds/last.preset");
    unsetenv("HOME");
    unsetenv("XDG_CONFIG_HOME");
    EXPECT_EQ(lastSettingsPath(problem), "");
    EXPECT_FALSE(problem.empty());
    if (home) setenv("HOME", oldHome.c_str(), 1);
    if (config) setenv("XDG_CONFIG_HOME", oldConfig.c_str(), 1);
}

TEST(History, UndoChangesOnlyWhatWasChanged) {
    History history;
    Settings s;
    Settings next = s;
    next.set(Id::Density, 2);
    history.add(s, next, 0);
    s = next;
    next.set(Id::Density, 3);
    history.add(s, next, 0.5);  // the same slider is still dragged
    s = next;
    s.set(Id::CameraX, 4);  // flown on
    history.undo(s);
    EXPECT_EQ(s[Id::Density], 1);
    EXPECT_EQ(s[Id::CameraX], 4);
    EXPECT_FALSE(history.canUndo());
    history.redo(s);
    EXPECT_EQ(s[Id::Density], 3);
}

TEST(Flying, SpeedDirectionAndPauses) {
    Settings s;
    Flight flight;
    const double z = s[Id::CameraZ];
    flight.press(Flight::Way::Forwards, true);
    flight.step(s, 0.1);
    EXPECT_NEAR(s[Id::CameraZ], z - 0.1 * std::cos(radians(s[Id::CameraPitch])), 1e-3);
    flight.releaseAll();
    EXPECT_FALSE(flight.isMoving());
    Settings t;
    flight.hurry(true);
    flight.press(Flight::Way::Up, true);
    flight.step(t, 0.1);
    EXPECT_NEAR(t[Id::CameraY] - Settings()[Id::CameraY], 0.2, 1e-3);
    const double y = t[Id::CameraY];
    flight.step(t, 100);
    EXPECT_NEAR(t[Id::CameraY] - y, 2 * Flight::longestStep, 1e-3);
    flight.releaseAll();
    flight.hurry(false);
    Settings r;
    flight.press(Flight::Way::Right, true);
    flight.step(r, 0.2);
    // The camera looks towards -z, so its right is +x.
    EXPECT_NEAR(r[Id::CameraX], 0.2, 1e-3);
}

TEST(Flying, TheMouseTurnsEquallyInBothDirectionsAndStopsAtTheVertical) {
    Settings s;
    Flight::turn(s, 10, -10);
    EXPECT_NEAR(std::abs(s[Id::CameraYaw] - Settings()[Id::CameraYaw]), 10 * Flight::degreesPerPixel, 1e-6);
    EXPECT_NEAR(s[Id::CameraPitch] - Settings()[Id::CameraPitch], 10 * Flight::degreesPerPixel, 1e-6);
    Flight::turn(s, 0, -10000);
    EXPECT_EQ(s[Id::CameraPitch], 90);
}

TEST(Flying, TheSunTravels) {
    Settings s;
    moveSun(s, 90);
    EXPECT_NE(s[Id::SunElevation], Settings()[Id::SunElevation]);
    for (int i = 0; i < 1000; ++i) {
        moveSun(s, 1.7);
        ASSERT_GE(s[Id::SunAzimuth], 0);
        ASSERT_LE(s[Id::SunAzimuth], 360);
    }
}

TEST(Quality_, LowerWhileMovingAndAsChosen) {
    Quality quality;
    quality.measured(400);
    const int moving = quality.perPixel(true);
    EXPECT_EQ(moving, 4);
    for (int i = 0; i < 40; ++i) quality.measured(5);
    EXPECT_EQ(quality.perPixel(false), 1);
    quality.choose(2);
    EXPECT_EQ(quality.perPixel(false), 2);
    EXPECT_GE(quality.rowsAtOnce(720), 1);
}

void wait(Supply& supply) {
    for (int i = 0; i < 6000 && !supply.isReady(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    ASSERT_TRUE(supply.isReady());
}

TEST(Background, OnlyWhatHasChangedIsCalculatedAgain) {
    Supply supply(4, [] {});
    Settings s = small();
    supply.request(s);
    wait(supply);
    const Parts first = supply.parts();
    ASSERT_TRUE(first.isComplete());
    s.set(Id::Density, 3);
    s.set(Id::ShapeRWeight, 1);
    s.set(Id::Coverage, 0.3);
    supply.request(s);
    wait(supply);
    EXPECT_EQ(supply.parts().shape, first.shape);
    EXPECT_EQ(supply.parts().detail, first.detail);
    EXPECT_EQ(supply.parts().field, first.field);
    s.set(Id::ShapeRFine, 9);
    // Asking does not wait for the calculation.
    const auto start = std::chrono::steady_clock::now();
    supply.request(s);
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::milliseconds(100));
    wait(supply);
    EXPECT_NE(supply.parts().shape, first.shape);
    EXPECT_EQ(supply.parts().detail, first.detail);
    s.terrainFile = "/is/not/there.pgm";
    supply.request(s);
    wait(supply);
    EXPECT_TRUE(supply.takeProblem());
    EXPECT_EQ(supply.parts().field, first.field);
}

}  // namespace
