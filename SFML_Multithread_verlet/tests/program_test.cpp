// Runs the finished programs like a user would.

#include <gtest/gtest.h>
#include <stdlib.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "output.hpp"
#include "verlet/scene.hpp"

using namespace verlet;

#ifndef _WIN32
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
    std::stringstream in(text);
    for (std::string part; std::getline(in, part, separator);) parts.push_back(part);
    return parts;
}

class Programs : public testing::Test {
protected:
    void SetUp() override {
        std::string name = (fs::temp_directory_path() / "verlet-test-XXXXXX").string();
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
    Outcome run(const std::string& arguments) const { return shell("'" VERLET_RUN "' " + arguments); }
    Outcome bench(const std::string& arguments) const { return shell("'" VERLET_BENCH "' " + arguments); }

    fs::path folder_;
};

TEST_F(Programs, RunReportsTheDefaultScene) {
    const Outcome outcome = run("--seconds 0.5");
    EXPECT_EQ(outcome.status, 0);
    EXPECT_EQ(outcome.errors, "");
    for (const char* part : {"scene            jet, seed 1, box 120 x 80", "simulated time   0.500 s in 240 steps",
                             "kinetic energy", "potential energy", "overlap", "largest speed", "checksum"}) {
        EXPECT_NE(outcome.output.find(part), std::string::npos) << part;
    }
}

TEST_F(Programs, ChecksumIsThatOfTheLibraryForAnyNumberOfThreads) {
    TaskPool pool(1);
    for (const SceneKind kind : all_scenes) {
        SceneOptions options = scene_defaults(kind);
        options.discs = 500;
        options.seed = 18446744073709551615u;
        Scene scene(options, pool);
        for (int frame = 0; frame < 60; ++frame) scene.advance_frame();
        for (const char* threads : {"1", "3", "auto"}) {
            const Outcome outcome = run(std::string("--checksum --discs 500 --seconds 1 --seed 18446744073709551615") +
                                        " --scene " + name_of(kind) + " --threads " + threads);
            EXPECT_EQ(outcome.output, apps::checksum_text(scene.world().checksum()) + "\n") << name_of(kind);
        }
    }
}

TEST_F(Programs, ChecksumCanBeComputedFromTheStateFile) {
    const Outcome outcome = run("--scene rain --discs 200 --seconds 2 --checksum --state state.csv");
    ASSERT_EQ(outcome.status, 0);
    const std::vector<std::string> lines = split(content_of(folder_ / "state.csv"), '\n');
    ASSERT_EQ(lines.size(), 201u);
    EXPECT_EQ(lines[0], "id,x,y,vx,vy");
    // Written again from the documentation: 40 bytes per disc, little-endian, FNV-1a.
    std::uint64_t hash = 14695981039346656037u;
    const auto eat = [&](std::uint64_t value) {
        for (int i = 0; i < 8; ++i) {
            hash ^= value % 256;
            hash *= 1099511628211u;
            value /= 256;
        }
    };
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::vector<std::string> fields = split(lines[i], ',');
        ASSERT_EQ(fields.size(), 5u);
        eat(std::stoull(fields[0]));
        for (int f = 1; f < 5; ++f) {
            const double value = std::strtod(fields[static_cast<std::size_t>(f)].c_str(), nullptr);
            std::uint64_t bits = 0;
            std::copy_n(reinterpret_cast<const unsigned char*>(&value), 8, reinterpret_cast<unsigned char*>(&bits));
            eat(bits);
        }
    }
    EXPECT_EQ(outcome.output, apps::checksum_text(hash) + "\n");
}

TEST_F(Programs, StatsHaveOneRowPerFrame) {
    const Outcome outcome = run("--scene block --discs 300 --seconds 1 --stats - --quiet");
    EXPECT_EQ(outcome.status, 0);
    EXPECT_EQ(outcome.errors, "");
    const std::vector<std::string> lines = split(outcome.output, '\n');
    ASSERT_EQ(lines.size(), 61u);
    EXPECT_EQ(lines[0], "t,discs,kinetic,potential,max_overlap,mean_overlap,max_speed,contacts");
    for (const std::string& line : lines) EXPECT_EQ(split(line, ',').size(), 8u);
    EXPECT_EQ(split(lines[60], ',')[0], "1");
    EXPECT_EQ(split(lines[60], ',')[1], "300");
}

TEST_F(Programs, ReportLeavesStandardOutputToTheCsv) {
    const Outcome outcome = run("--discs 50 --seconds 0.1 --state -");
    EXPECT_EQ(outcome.status, 0);
    EXPECT_EQ(outcome.output.rfind("id,x,y,vx,vy\n", 0), 0u);
    EXPECT_EQ(outcome.output.find("checksum"), std::string::npos);
    EXPECT_NE(outcome.errors.find("checksum"), std::string::npos);
}

TEST_F(Programs, NumbersIgnoreTheLanguageOfTheSystem) {
    const Outcome plain = shell("LC_ALL=C '" VERLET_RUN "' --seconds 0.25 --size 60.5x40.5 --discs 500");
    const Outcome german = shell("LC_ALL=de_DE.UTF-8 '" VERLET_RUN "' --seconds 0.25 --size 60.5x40.5 --discs 500");
    EXPECT_EQ(plain.status, 0);
    EXPECT_EQ(plain.output, german.output);
    EXPECT_NE(plain.output.find("60.5 x 40.5"), std::string::npos);
}

TEST_F(Programs, WrongUsageGivesStatusTwoAndAMessage) {
    const std::vector<std::string> wrong = {
        "--nonsense", "-x", "file", "--discs", "--discs 0", "--discs -5", "--discs 12abc", "--discs 1.5",
        "--discs 5000001", "--discs ''", "--discs=", "--scene snow", "--size 100", "--size 0x10", "--size 0.5x10",
        "--size nanx10", "--size 10x-10", "--size 10x10x10", "--size 1e10x10", "--threads 0", "--threads -1",
        "--threads 257", "--threads many", "--seconds nan", "--seconds inf", "--seconds -1", "--seconds 1s",
        "--seconds 1e9", "--steps 0", "--steps 1001", "--iterations 0", "--gravity 1", "--gravity 1,nan",
        "--gravity 1,2,3", "--drag -1", "--drag 1e4", "--restitution 1.5", "--seed -1", "--seed 18446744073709551616",
        "--seed 0x10", "--radius 0", "--quiet=yes", "--discs 1200 --size 30x30", "--scene gas --discs 901 --size 30x30",
        "--state - --stats -", "--state a.csv --stats a.csv", "--state a.csv --stats ./a.csv"};
    for (const std::string& arguments : wrong) {
        const Outcome outcome = run(arguments);
        EXPECT_EQ(outcome.status, 2) << arguments;
        EXPECT_EQ(outcome.errors.rfind("verlet-run: ", 0), 0u) << arguments << ": " << outcome.errors;
        EXPECT_EQ(outcome.output, "") << arguments;
    }
    for (const char* arguments :
         {"--discs 100,", "--discs ,", "--threads 1,0", "--csv", "--seconds 0", "--scene jet"}) {
        EXPECT_EQ(bench(arguments).status, 2) << arguments;
    }
}

TEST_F(Programs, AFailedRunGivesStatusOne) {
    EXPECT_EQ(run("--seconds 0.1 --state missing/folder.csv").status, 1);
    EXPECT_EQ(run("--seconds 0.1 --stats .").status, 1);
    EXPECT_EQ(run("--seconds 0.1 --state ''").status, 1);
    EXPECT_EQ(run("--seconds 0.1 --stats=").status, 1);
    EXPECT_EQ(bench("--discs 10 --seconds 0.01 --warm-up 0 --csv ''").status, 1);
    EXPECT_EQ(bench("--discs 10 --seconds 0.01 --warm-up 0 --csv missing/x.csv").status, 1);
    if (fs::exists("/dev/full")) {
        for (const char* arguments : {"--state /dev/full", "--stats /dev/full"}) {
            const Outcome outcome = run(std::string("--seconds 0.1 ") + arguments);
            EXPECT_EQ(outcome.status, 1);
            EXPECT_NE(outcome.errors.find("cannot write"), std::string::npos);
        }
        EXPECT_EQ(shell("sh -c \"'" VERLET_RUN "' --seconds 0.1 >/dev/full\"").status, 1);
    }
}

TEST_F(Programs, ARefusedCommandLeavesFilesAlone) {
    ASSERT_EQ(shell("sh -c 'echo precious >a.csv; ln a.csv hard.csv; ln -s a.csv soft.csv'").status, 0);
    for (const char* arguments : {"--state a.csv --stats ./a.csv", "--state a.csv --stats hard.csv",
                                  "--state soft.csv --stats a.csv", "--state a.csv --discs 9000 --size 30x30"}) {
        EXPECT_EQ(run(std::string("--seconds 0.1 ") + arguments).status, 2) << arguments;
        EXPECT_EQ(content_of(folder_ / "a.csv"), "precious\n") << arguments;
    }
}

TEST_F(Programs, WithoutStandardOutputTheReportDoesNotEndUpInAFile) {
    // The first file that is opened then gets the number of standard output.
    const Outcome outcome = shell("sh -c \"'" VERLET_RUN "' --discs 10 --seconds 0.1 --state state.csv >&-\"");
    EXPECT_EQ(outcome.status, 1);
    EXPECT_NE(outcome.errors.find("cannot write the report"), std::string::npos) << outcome.errors;
    EXPECT_EQ(content_of(folder_ / "state.csv").find("checksum"), std::string::npos);
}

TEST_F(Programs, WarnsIfDiscsCanFlyThroughEachOther) {
    const Outcome fast = run("--radius 0.01 --discs 50 --seconds 1");
    EXPECT_EQ(fast.status, 0);
    EXPECT_NE(fast.errors.find("discs can fly through each other; try --steps "), std::string::npos) << fast.errors;
    EXPECT_NE(fast.output.find("checksum"), std::string::npos);
    EXPECT_EQ(run("--radius 0.01 --discs 50 --seconds 1 --steps 100").errors, "");
}

TEST_F(Programs, HelpAndVersion) {
    for (const std::string program : {VERLET_RUN, VERLET_BENCH}) {
        const Outcome help = shell("'" + program + "' --help");
        EXPECT_EQ(help.status, 0);
        EXPECT_NE(help.output.find("Usage: "), std::string::npos);
        const Outcome version = shell("'" + program + "' --version");
        EXPECT_EQ(version.status, 0);
        EXPECT_NE(version.output.find(" 1.0.0\n"), std::string::npos);
    }
}

TEST_F(Programs, TinyBenchmark) {
    const Outcome outcome = bench("--discs 100,200 --threads 1,2 --seconds 0.05 --warm-up 0.05 --csv bench.csv");
    ASSERT_EQ(outcome.status, 0) << outcome.errors;
    EXPECT_NE(outcome.output.find("processors: "), std::string::npos);
    const std::vector<std::string> lines = split(content_of(folder_ / "bench.csv"), '\n');
    ASSERT_EQ(lines.size(), 5u);
    EXPECT_EQ(split(lines[0], ',').size(), 9u);
    const std::vector<std::string> first = split(lines[1], ',');
    const std::vector<std::string> second = split(lines[2], ',');
    ASSERT_EQ(first.size(), 9u);
    ASSERT_EQ(second.size(), 9u);
    EXPECT_EQ(first[0], "100");
    EXPECT_EQ(first[2], "24");
    EXPECT_EQ(first[7], "1");
    EXPECT_EQ(second[1], "2");
    EXPECT_EQ(first[8], second[8]) << "same checksum for any number of threads";
}

TEST_F(Programs, BenchmarkWarnsAboutTooManyThreads) {
    const Outcome outcome = bench("--discs 50 --threads 256 --seconds 0.02 --warm-up 0 --csv -");
    EXPECT_EQ(outcome.status, 0);
    if (TaskPool::hardware_threads() < 256) {
        EXPECT_NE(outcome.errors.find("warning: more threads than processors"), std::string::npos);
    }
    EXPECT_EQ(outcome.output.rfind("discs,threads,", 0), 0u);
    EXPECT_NE(outcome.output.find("\n50,256,8,"), std::string::npos) << "no speed-up without a run with one thread";
}

#ifdef VERLET_VIEW

TEST_F(Programs, ViewerWithoutADisplayEndsWithAMessage) {
    for (const char* display : {"-u DISPLAY", "DISPLAY=:4711"}) {
        const Outcome outcome =
            shell(std::string("env -u WAYLAND_DISPLAY ") + display + " '" VERLET_VIEW "' --frames 5");
        EXPECT_EQ(outcome.status, 1) << display;
        EXPECT_NE(outcome.errors.find("verlet-view: no display"), std::string::npos) << outcome.errors;
    }
}

TEST_F(Programs, ViewerRefusesWrongUsage) {
    for (const char* arguments : {"--frames 0", "--what", "--screenshot a.png", "--discs 9000 --size 30x30",
                                  "--frames 5 --screenshot a.gif", "--frames 5 --screenshot png"}) {
        EXPECT_EQ(shell(std::string("env -u DISPLAY '" VERLET_VIEW "' ") + arguments).status, 2) << arguments;
    }
}

#ifdef XVFB_RUN
TEST_F(Programs, ViewerShowsTheSameBitsAsTheRunWithoutAWindow) {
    // LIBGL_ALWAYS_SOFTWARE: the drawing must not depend on a graphics card.
    // TSAN_OPTIONS only matters in a build with the thread sanitizer: it knows nothing about how the threads inside
    // the graphics driver work together and would report them.
    const Outcome viewer = shell(
        // Counting from a number of our own, because two searches at the same time can end up with the same display.
        "env LIBGL_ALWAYS_SOFTWARE=1 TSAN_OPTIONS=ignore_noninstrumented_modules=1 '" XVFB_RUN "' -a -n " +
        std::to_string(1000 + getpid() % 20000) +
        " -s '-screen 0 1024x768x24' sh -c \"'" VERLET_VIEW
        "' --frames 60 --discs 400 --seed 3 --threads 2 --screenshot last.png >view.txt 2>view.err\"");
    const std::string errors = content_of(folder_ / "view.err");
    if (errors.find("no display with OpenGL") != std::string::npos) {
        GTEST_SKIP() << "the virtual display has no OpenGL";
    }
    ASSERT_EQ(viewer.status, 0) << errors;
    const Outcome plain = run("--seconds 1 --discs 400 --seed 3 --threads 2");
    EXPECT_EQ(content_of(folder_ / "view.txt"), plain.output);
    EXPECT_GT(fs::file_size(folder_ / "last.png"), 1000u);
}
#endif
#endif

}  // namespace
#endif
