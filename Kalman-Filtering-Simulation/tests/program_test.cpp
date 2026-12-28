// Runs the finished programs like a user would.

#include <gtest/gtest.h>
#include <stdlib.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>

#include "output.hpp"
#include "support.hpp"

using namespace kfs;

namespace {

namespace fs = std::filesystem;

struct Outcome {
    int status = -1;  // 1000 + signal number if the program was killed
    std::string output;
    std::string errors;
};

std::string content_of(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

std::vector<std::string> split(const std::string& text, char separator) {
    std::vector<std::string> parts;
    std::string part;
    for (const char c : text) {
        if (c == separator) {
            parts.push_back(part);
            part.clear();
        } else {
            part += c;
        }
    }
    if (!part.empty() || separator == ',') parts.push_back(part);
    return parts;
}

using Table = std::vector<std::map<std::string, std::string>>;

/// Reads CSV with a header. Every row must have as many fields as the header.
Table table_of(const std::string& text) {
    const std::vector<std::string> lines = split(text, '\n');
    const std::vector<std::string> names = split(lines.at(0), ',');
    Table table;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::vector<std::string> fields = split(lines[i], ',');
        EXPECT_EQ(fields.size(), names.size()) << lines[i];
        std::map<std::string, std::string> row;
        for (std::size_t k = 0; k < std::min(names.size(), fields.size()); ++k) row[names[k]] = fields[k];
        table.push_back(row);
    }
    return table;
}

class Programs : public testing::Test {
protected:
    void SetUp() override {
        std::string name = (fs::temp_directory_path() / "kfs-test-XXXXXX").string();
        ASSERT_NE(mkdtemp(name.data()), nullptr);
        folder_ = name;
    }
    void TearDown() override { fs::remove_all(folder_); }

    Outcome shell(const std::string& command) const {
        const std::string all = "cd '" + folder_.string() + "' && " + command + " >out.txt 2>err.txt </dev/null";
        const int status = std::system(all.c_str());
        Outcome outcome;
        if (WIFEXITED(status)) outcome.status = WEXITSTATUS(status);
        if (WIFSIGNALED(status)) outcome.status = 1000 + WTERMSIG(status);
        outcome.output = content_of(folder_ / "out.txt");
        outcome.errors = content_of(folder_ / "err.txt");
        return outcome;
    }
    Outcome kfsim(const std::string& arguments) const { return shell("'" KFSIM "' " + arguments); }
    void write(const std::string& name, const std::string& text) const {
        std::ofstream(folder_ / name, std::ios::binary) << text;
    }
    fs::path folder_;
};

/// A run without any option has to follow the vehicle.
TEST_F(Programs, RunWithoutOptionsFollowsTheVehicle) {
    const Outcome outcome = kfsim("run --csv run.csv");
    ASSERT_EQ(outcome.status, 0) << outcome.errors;
    EXPECT_EQ(outcome.errors, "");
    for (const char* part : {"scenario      sharp turns at constant speed", "filter        ekf, seed 1", "1500 steps of 0.1 s",
                             "position      RMSE", "heading       RMSE", "gyro offset   error at the end",
                             "NEES          whole state", "(expected 5)", "gps "}) {
        EXPECT_NE(outcome.output.find(part), std::string::npos) << part;
    }
    const Table rows = table_of(content_of(folder_ / "run.csv"));
    ASSERT_EQ(rows.size(), 1500u);
    EXPECT_EQ(rows[0].at("t"), "0.1");
    EXPECT_EQ(rows[2].at("t"), "0.3");
    EXPECT_EQ(rows[1499].at("t"), "150");
    EXPECT_EQ(rows[0].at("est_x"), "") << "no estimate yet";
    EXPECT_EQ(rows[0].at("nees"), "");
    double moved = 0.0;
    for (std::size_t i = 300; i < rows.size(); ++i) {
        const double dx = std::stod(rows[i].at("est_x")) - std::stod(rows[i].at("true_x"));
        const double dy = std::stod(rows[i].at("est_y")) - std::stod(rows[i].at("true_y"));
        ASSERT_LT(std::hypot(dx, dy), 15.0) << rows[i].at("t");
        moved = std::max(moved, std::abs(std::stod(rows[i].at("est_x")) - std::stod(rows[300].at("est_x"))));
    }
    EXPECT_GT(moved, 50.0);
}

TEST_F(Programs, CsvIsCleanAndComplete) {
    for (const char* filter : {"lkf", "ekf", "ukf"}) {
        const Outcome outcome =
            kfsim(std::string("run --scenario hard --duration 60 --csv - --measurements m.csv --filter ") + filter);
        ASSERT_EQ(outcome.status, 0) << outcome.errors;
        EXPECT_NE(outcome.errors.find("position      RMSE"), std::string::npos) << "the report moves out of the way";
        EXPECT_EQ(outcome.output.rfind("t,true_x,true_y,true_heading_deg,true_speed,true_gyro_offset_deg_s,est_x,", 0), 0u);
        const Table rows = table_of(outcome.output);
        ASSERT_EQ(rows.size(), 600u);
        for (const auto& row : rows) {
            for (const auto& [name, value] : row) {
                if (value.empty()) continue;
                std::size_t end = 0;
                ASSERT_TRUE(std::isfinite(std::stod(value, &end))) << name;
                ASSERT_EQ(end, value.size()) << name << ' ' << value;
            }
            for (const char* name : {"true_heading_deg", "est_heading_deg"}) {
                if (row.at(name).empty()) continue;
                ASSERT_GT(std::stod(row.at(name)), -180.0);
                ASSERT_LE(std::stod(row.at(name)), 180.0);
            }
            if (filter == std::string("lkf")) {
                ASSERT_EQ(row.at("est_gyro_offset_deg_s"), "");
            }
        }
        const Table measurements = table_of(content_of(folder_ / "m.csv"));
        std::map<std::string, int> sensors, verdicts;
        for (const auto& m : measurements) {
            ++sensors[m.at("sensor")];
            ++verdicts[m.at("verdict")];
            ASSERT_EQ(m.at("accepted"), m.at("verdict") == "used" ? "1" : "0");
            if (m.at("sensor") == "beacon" && m.at("accepted") == "1") {
                ASSERT_EQ(m.at("assigned_beacon"), m.at("true_beacon"));
                ASSERT_NE(m.at("nis"), "");
            }
        }
        EXPECT_EQ(sensors["gyro"], 600);
        EXPECT_GT(sensors["gps"], 30);
        EXPECT_GT(sensors["beacon"], 1000);
        EXPECT_GT(verdicts[filter == std::string("lkf") ? "ignored" : "used"], 1000);
    }
}

TEST_F(Programs, SameSeedSameBytes) {
    const std::string base = "run --scenario hard-anonymous --duration 40 --csv - ";
    const Outcome first = kfsim(base + "--seed 18446744073709551615");
    EXPECT_EQ(first.status, 0);
    EXPECT_EQ(first.output, kfsim(base + "--seed 18446744073709551615").output);
    EXPECT_NE(first.output, kfsim(base + "--seed 0").output);
    EXPECT_EQ(first.output, shell("env LC_ALL=de_DE.UTF-8 LANG=de_DE.UTF-8 '" KFSIM "' " + base +
                                  "--seed=18446744073709551615").output);
}

TEST_F(Programs, ShownScenariosGiveTheSameRun) {
    for (const BuiltinScenario& b : builtin_scenarios()) {
        const Outcome shown = kfsim("show " + b.name);
        ASSERT_EQ(shown.status, 0);
        write("copy.txt", shown.output);
        const std::string rest = " --duration 30 --csv - --quiet";
        const Outcome original = kfsim("run --scenario " + b.name + rest);
        ASSERT_EQ(original.status, 0);
        EXPECT_EQ(original.output, kfsim("run --scenario copy.txt" + rest).output) << b.name;
        EXPECT_EQ(original.errors, "");
    }
    write("copy.txt", kfsim("show turns").output);
    EXPECT_EQ(shell("sh -c \"'" KFSIM "' run --scenario - <copy.txt\"").output, kfsim("run").output);
}

TEST_F(Programs, ListNamesAllScenarios) {
    const Outcome list = kfsim("list");
    EXPECT_EQ(list.status, 0);
    const std::vector<std::string> lines = split(list.output, '\n');
    ASSERT_EQ(lines.size(), builtin_scenarios().size());
    for (std::size_t i = 0; i < lines.size(); ++i) EXPECT_EQ(lines[i].rfind(builtin_scenarios()[i].name + " ", 0), 0u);
}

TEST_F(Programs, CompareShowsAllFilters) {
    const Outcome outcome = kfsim("compare --scenario turns-beacons --duration 40 --runs 2");
    ASSERT_EQ(outcome.status, 0) << outcome.errors;
    for (const char* part : {"\nlkf ", "\nekf ", "\nukf "}) EXPECT_NE(outcome.output.find(part), std::string::npos);
    EXPECT_EQ(outcome.errors, "kfsim: warning: the linear filter uses GPS only and ignores the gyro and the beacons\n")
        << "once, not for every seed";
}

TEST_F(Programs, CheckReportsNeesAndNis) {
    const Outcome outcome = kfsim("check --scenario turns-beacons --duration 40 --runs 3 --filter ukf");
    ASSERT_EQ(outcome.status, 0) << outcome.errors;
    for (const char* part : {"filter    ukf", "3 in all; 400 of 400 steps", "NEES, whole state", "NIS, GPS", "NIS, beacons"}) {
        EXPECT_NE(outcome.output.find(part), std::string::npos) << part << '\n' << outcome.output;
    }
}

TEST_F(Programs, HelpAndVersion) {
    for (const char* arguments : {"--help", "help", "run --help", "show --help"}) {
        const Outcome outcome = kfsim(arguments);
        EXPECT_EQ(outcome.status, 0);
        EXPECT_NE(outcome.output.find("--measurements"), std::string::npos);
    }
    EXPECT_EQ(kfsim("--version").output.rfind("kfsim ", 0), 0u);
}

TEST_F(Programs, WrongUsageEndsWithStatusTwo) {
    write("bad.txt", "[gps]\nnoise_m = -1\n");
    for (const char* arguments :
         {"", "fly", "run --seed -1", "run --seed 18446744073709551616", "run --seed 1.5", "run --seed ''", "run --seed 0x10",
          "run --seed", "run --filter pf", "run --what", "run extra", "run --quiet=yes", "run --duration 0", "run --duration -5",
          "run --duration nan", "run --duration 1e6 --scenario big.txt", "run --scenario missing.txt", "run --scenario .",
          "run --scenario bad.txt", "run --csv - --measurements -", "run --csv a.csv --measurements a.csv", "compare --filter ekf", "compare --runs 0",
          "check --runs 10001", "check --csv x", "show", "show nothing", "show straight turns", "list all"}) {
        const Outcome outcome = kfsim(arguments);
        EXPECT_EQ(outcome.status, 2) << arguments;
        EXPECT_EQ(outcome.output, "") << arguments;
        EXPECT_NE(outcome.errors.find("kfsim: "), std::string::npos) << arguments;
    }
    EXPECT_NE(kfsim("run --scenario bad.txt").errors.find("bad.txt:2: noise must be"), std::string::npos);
}

TEST_F(Programs, NoFileIsWrittenTwiceOrOverItsOwnScenario) {
    const std::string scenario = "[scenario]\nduration_s = 2\n[gps]\n";
    write("own.txt", scenario);
    fs::create_symlink("own.txt", folder_ / "link.txt");
    write("old.csv", "old");
    fs::create_symlink("old.csv", folder_ / "b.csv");
    for (const char* arguments :
         {"--csv own.txt", "--csv ./own.txt", "--csv link.txt", "--measurements \"$PWD/own.txt\"",
          "--csv a.csv --measurements ./a.csv", "--csv b.csv --measurements old.csv"}) {
        const Outcome outcome = kfsim(std::string("run --scenario own.txt ") + arguments);
        EXPECT_EQ(outcome.status, 2) << arguments;
        EXPECT_EQ(content_of(folder_ / "own.txt"), scenario) << arguments;
        EXPECT_FALSE(fs::exists(folder_ / "a.csv")) << arguments;
        EXPECT_EQ(content_of(folder_ / "old.csv"), "old") << arguments;
    }
    EXPECT_EQ(kfsim("run --scenario own.txt --csv a.csv --measurements c.csv").status, 0);
    EXPECT_EQ(kfsim("run --scenario own.txt --csv a.csv --measurements c.csv").status, 0) << "writing again is fine";
    EXPECT_EQ(kfsim("run --duration 2 --csv turns").status, 0) << "the built-in scenario of this name is no file";
}

TEST_F(Programs, FailedOutputEndsWithStatusOne) {
    for (const char* arguments : {"run --csv missing/x.csv", "run --csv ''", "run --measurements missing/x.csv", "run --csv ."}) {
        const Outcome outcome = kfsim(arguments);
        EXPECT_EQ(outcome.status, 1) << arguments;
        EXPECT_NE(outcome.errors.find("cannot write to"), std::string::npos) << arguments;
    }
    if (fs::exists("/dev/full")) {
        EXPECT_EQ(kfsim("run --csv /dev/full").status, 1);
        EXPECT_EQ(shell("sh -c \"'" KFSIM "' run --csv - >/dev/full\"").status, 1);
        EXPECT_EQ(shell("sh -c \"'" KFSIM "' run >/dev/full\"").status, 1);
        EXPECT_EQ(shell("sh -c \"'" KFSIM "' --help >/dev/full\"").status, 1);
    }
}

TEST_F(Programs, ABrokenFilterEndsWithStatusOne) {
    // 1000 km of uncertainty and a receiver without noise: too many digits for a covariance matrix.
    write("extreme.txt", "[vehicle]\nstart = 0 0 0 5\n[gps]\nnoise_m = 0\n[filter]\nstart_sd = 1000000 1000000 1000000\n"
                         "[course]\nhold 60 5\n");
    const Outcome outcome = kfsim("run --scenario extreme.txt");
    EXPECT_EQ(outcome.status, 1);
    EXPECT_NE(outcome.errors.find("the filter has failed"), std::string::npos) << outcome.errors;
}

#ifdef KFVIEW

TEST_F(Programs, ViewerDrawsAndReportsTheSameRun) {
    const std::string common = "--scenario hard-anonymous --filter ukf --seed 9 ";
    const Outcome viewer = shell("env SDL_VIDEODRIVER=dummy '" KFVIEW "' --frames 100 --screenshot last.bmp " + common);
    ASSERT_EQ(viewer.status, 0) << viewer.errors;
    EXPECT_EQ(viewer.output, kfsim("run --duration 10 " + common).output);
    const std::string picture = content_of(folder_ / "last.bmp");
    EXPECT_GT(picture.size(), 1280u * 800u * 3u);
    EXPECT_EQ(picture.rfind("BM", 0), 0u);
}

TEST_F(Programs, ViewerWithoutADisplayEndsWithAMessage) {
    for (const char* display : {"-u DISPLAY", "DISPLAY=:4711"}) {
        const Outcome outcome =
            shell(std::string("env -u SDL_VIDEODRIVER -u WAYLAND_DISPLAY ") + display + " timeout 20 '" KFVIEW "'");
        EXPECT_EQ(outcome.status, 1) << display;
        EXPECT_NE(outcome.errors.find("kfview: "), std::string::npos) << outcome.errors;
    }
}

TEST_F(Programs, ViewerRefusesWrongUsage) {
    for (const char* arguments : {"--frames 0", "--what", "--screenshot a.bmp", "--scenario missing", "--filter x"}) {
        EXPECT_EQ(shell(std::string("env SDL_VIDEODRIVER=dummy '" KFVIEW "' ") + arguments).status, 2) << arguments;
    }
    EXPECT_EQ(shell("env SDL_VIDEODRIVER=dummy '" KFVIEW "' --frames 3 --screenshot missing/a.bmp").status, 1);
    EXPECT_EQ(shell("env SDL_VIDEODRIVER=nonsense '" KFVIEW "' --frames 3").status, 1);
    write("own.txt", "[gps]\n");
    EXPECT_EQ(shell("env SDL_VIDEODRIVER=dummy '" KFVIEW "' --frames 3 --scenario own.txt --screenshot own.txt").status, 2);
    EXPECT_EQ(content_of(folder_ / "own.txt"), "[gps]\n");
    EXPECT_EQ(shell("'" KFVIEW "' --help").status, 0) << "needs no display";
}

#endif

}  // namespace
#endif
