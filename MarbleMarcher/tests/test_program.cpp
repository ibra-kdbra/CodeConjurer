// The program as its user sees it: options, output, exit status. No display is needed.
#include <gtest/gtest.h>

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <thread>

#include "core/lines.hpp"
#include "core/options.hpp"
#include "core/replay.hpp"
#include "core/version.hpp"
#include "folder.hpp"
#include "level_texts.hpp"

namespace marble {
namespace {

using testing_files::contents;
using testing_files::Folder;

struct Ended {
    int status = -1;
    std::string out, err;
};

class Program : public ::testing::Test {
protected:
    // Starts the program without display and without the player's own folders.
    pid_t start(std::vector<std::string> words, const std::string& out = "") {
        const std::string output = out.empty() ? folder / "out" : out;
        const std::string errors = folder / "err";
        const pid_t child = fork();
        if (child == 0) {
            const int o = open(output.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
            const int e = open(errors.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
            dup2(o, 1);
            dup2(e, 2);
            unsetenv("DISPLAY");
            unsetenv("WAYLAND_DISPLAY");
            setenv("SDL_VIDEODRIVER", "x11", 1);
            setenv("XDG_DATA_HOME", (folder / "share").c_str(), 1);
            words.insert(words.begin(), MARBLE_PROGRAM);
            std::vector<char*> arguments;
            for (std::string& word : words) arguments.push_back(word.data());
            arguments.push_back(nullptr);
            execv(MARBLE_PROGRAM, arguments.data());
            _exit(127);
        }
        return child;
    }
    Ended run(const std::vector<std::string>& words) {
        const pid_t child = start(words);
        int status = 0;
        waitpid(child, &status, 0);
        return {WIFEXITED(status) ? WEXITSTATUS(status) : 1000 + status, contents(folder / "out"), contents(folder / "err")};
    }
    static std::string firstRun() { return std::string(MARBLE_RUNS) + "/level-01.replay"; }

    Folder folder;
};

TEST_F(Program, HelpAndVersion) {
    const Ended help = run({"--help"});
    EXPECT_EQ(help.status, 0);
    EXPECT_EQ(help.err, "");
    EXPECT_EQ(help.out, helpText());
    EXPECT_EQ(run({"--version"}).out, std::string("MarbleMarcher ") + programVersion + "\n");
}

TEST_F(Program, WrongUseGivesStatusTwo) {
    const std::vector<std::vector<std::string>> wrong = {
        {"--nothing"}, {"word"}, {"--level"}, {"--level", "0"}, {"--level", "201"}, {"--level", "1x"}, {"--level", ""},
        {"--level", "99999999999999999999"}, {"--size", "100"}, {"--size", "100x"}, {"--size", "x100"}, {"--size", "0x0"},
        {"--size", "-5x5"}, {"--size", "20000x100"}, {"--scale", "24"}, {"--scale", "201"}, {"--headless"}, {"--time", "1"},
        {"--render", "x.ppm"}, {"--render", "x.ppm", "--level", "1", "--time", "nan"}, {"--render", "x.ppm", "--level", "1", "--time", "-1"},
        {"--level", "1", "--level-file", "x"}, {"--runs", "x"}, {"--record", "x", "--headless", "--replay", "y"},
        {"--render", folder / "x.ppm", "--level", "199"}, {"--render", folder / "x.ppm", "--level", "1", "--size", "16384x16384"}};
    for (const auto& words : wrong) {
        const Ended ended = run(words);
        EXPECT_EQ(ended.status, 2) << words[0];
        EXPECT_EQ(ended.out, "") << words[0];
        EXPECT_EQ(ended.err.substr(0, 15), "MarbleMarcher: ") << words[0] << ": " << ended.err;
    }
}

TEST_F(Program, ListsTheLevels) {
    const Ended ended = run({"--list-levels"});
    EXPECT_EQ(ended.status, 0);
    EXPECT_EQ(std::count(ended.out.begin(), ended.out.end(), '\n'), static_cast<std::ptrdiff_t>(allLevels().size()) + 1);
    for (const Level& level : allLevels()) EXPECT_NE(ended.out.find(level.name), std::string::npos) << level.name;
    EXPECT_FALSE(std::filesystem::exists(folder / "share"));  // looking changes nothing
}

TEST_F(Program, CalculatesAReplay) {
    const Replay replay = Replay::readFile(firstRun());
    const Ended ended = run({"--replay", firstRun(), "--headless"});
    EXPECT_EQ(ended.status, 0) << ended.err;
    EXPECT_EQ(ended.out, "level 1  steps " + std::to_string(*replay.result) + "  time " + timeText(*replay.result) + "  goal\n");
}

TEST_F(Program, AReplayWithAnotherResultGivesStatusOne) {
    Replay replay = Replay::readFile(firstRun());
    replay.result = *replay.result - 1;
    testing_files::write(folder / "r", replay.text());
    EXPECT_EQ(run({"--replay", folder / "r", "--headless"}).status, 1);
    replay.result.reset();
    testing_files::write(folder / "r", replay.text());
    EXPECT_EQ(run({"--replay", folder / "r", "--headless"}).status, 1);
}

TEST_F(Program, RefusesReplaysThatDoNotFit) {
    Replay replay = Replay::readFile(firstRun());
    replay.levelSum = "0123456789abcdef";
    testing_files::write(folder / "r", replay.text());
    const Ended other = run({"--replay", folder / "r", "--headless"});
    EXPECT_EQ(other.status, 2);
    EXPECT_NE(other.err.find("another version of the level"), std::string::npos) << other.err;
    std::string text = replay.text();
    text.insert(text.find("inputs\n") + 7, "12 w\n");
    testing_files::write(folder / "r", text);
    const Ended damaged = run({"--replay", folder / "r", "--headless"});
    EXPECT_EQ(damaged.status, 2);
    EXPECT_NE(damaged.err.find("line 8"), std::string::npos) << damaged.err;
    EXPECT_EQ(run({"--replay", folder / "missing", "--headless"}).status, 2);
    EXPECT_EQ(run({"--replay", folder.path(), "--headless"}).status, 2);
}

TEST_F(Program, PlaysReplaysOfLevelFiles) {
    testing_files::write(folder / "own.level", testing_levels::plainText);
    const Level level = testing_levels::plain();
    Replay replay;
    replay.levelName = level.name;
    replay.levelSum = level.sum;
    replay.program = programVersion;
    replay.add({Steering::ahead, 0}, 300);
    replay.result = playReplay(replay, level).steps();
    testing_files::write(folder / "r", replay.text());
    EXPECT_EQ(run({"--replay", folder / "r", "--headless", "--level-file", folder / "own.level"}).status, 0);
    const Ended nameless = run({"--replay", folder / "r", "--headless"});
    EXPECT_EQ(nameless.status, 2);
    EXPECT_NE(nameless.err.find("--level-file"), std::string::npos);
}

TEST_F(Program, ChecksLevels) {
    testing_files::write(folder / "own.level", testing_levels::plainText);
    const Ended good = run({"--check", "--level-file", folder / "own.level"});
    EXPECT_EQ(good.status, 0) << good.out;
    std::string text = testing_levels::plainText;
    text.replace(text.find("start = 1 0.05 1"), 16, "start = 1 0.02 1");
    testing_files::write(folder / "own.level", text);
    const Ended bad = run({"--check", "--level-file", folder / "own.level"});
    EXPECT_EQ(bad.status, 1);
    EXPECT_NE(bad.out.find("start is not free"), std::string::npos) << bad.out;
    testing_files::write(folder / "own.level", text + "radius = 2\n");
    const Ended broken = run({"--check", "--level-file", folder / "own.level"});
    EXPECT_EQ(broken.status, 2);
    EXPECT_NE(broken.err.find("line 18"), std::string::npos) << broken.err;
    EXPECT_EQ(run({"--check", "--level", "1", "--runs", folder / "none"}).status, 1);
}

TEST_F(Program, DrawsTheSamePictureTwice) {
    for (const std::string& name : {std::string("a.ppm"), std::string("b.ppm")}) {
        const Ended ended = run({"--render", folder / name, "--level", "2", "--time", "1.5", "--size", "96x54"});
        EXPECT_EQ(ended.status, 0) << ended.err;
        EXPECT_EQ(ended.out, "level 2  96x54  " + (folder / name) + "\n");
    }
    const std::string picture = contents(folder / "a.ppm");
    EXPECT_EQ(picture.size(), 13u + 96 * 54 * 3);
    EXPECT_EQ(picture, contents(folder / "b.ppm"));
    EXPECT_EQ(run({"--render", folder / "c.ppm", "--replay", firstRun(), "--time", "2", "--size", "32x18"}).status, 0);
    EXPECT_EQ(run({"--render", "/dev/full", "--level", "1", "--size", "32x18"}).status, 1);
    EXPECT_EQ(run({"--render", folder / "no/a.ppm", "--level", "1", "--size", "32x18"}).status, 1);
}

TEST_F(Program, SaysWhenTheOutputCannotBeWritten) {
    const pid_t child = start({"--list-levels"}, "/dev/full");
    int status = 0;
    waitpid(child, &status, 0);
    EXPECT_EQ(WEXITSTATUS(status), 2);
}

TEST_F(Program, SignalsEndItNormally) {
    for (const int signal : {SIGINT, SIGTERM}) {
        const pid_t child = start({"--render", folder / "big.ppm", "--level", "1", "--size", "4000x4000"});
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        const auto begin = std::chrono::steady_clock::now();
        kill(child, signal);
        int status = 0;
        waitpid(child, &status, 0);
        EXPECT_TRUE(WIFEXITED(status));
        EXPECT_EQ(WEXITSTATUS(status), 0);
        EXPECT_LT(std::chrono::steady_clock::now() - begin, std::chrono::seconds(5));  // usually far below one
        EXPECT_FALSE(std::filesystem::exists(folder / "big.ppm"));
    }
}

TEST_F(Program, WithoutADisplayTheStatusIsOne) {
    const Ended ended = run({"--mute"});
    EXPECT_EQ(ended.status, 1);
    EXPECT_EQ(ended.err.substr(0, 15), "MarbleMarcher: ") << ended.err;
}

}  // namespace
}  // namespace marble
