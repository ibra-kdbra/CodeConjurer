#include "scratch_directory.h"
#include "statistics.h"

#include <gtest/gtest.h>

#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iterator>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace hangman;

namespace {

using Lines = std::vector<std::string>;

class Environment {
public:
    Environment(const char* name, const char* value) : name_(name) {
        const char* old = std::getenv(name);
        had_ = old != nullptr;
        old_ = had_ ? old : "";
        value != nullptr ? setenv(name, value, 1) : unsetenv(name);
    }
    ~Environment() { had_ ? setenv(name_, old_.c_str(), 1) : unsetenv(name_); }
    Environment(const Environment&) = delete;
    Environment& operator=(const Environment&) = delete;

private:
    const char* name_;
    bool had_;
    std::string old_;
};

} // namespace

TEST(Statistics, CountsRoundsSeriesAndPoints) {
    Statistics s;
    s.add("a", true, 50);
    s.add("b", true, 10);
    EXPECT_EQ(s.series, 2u);
    s.add("c", false, 0);
    EXPECT_EQ(s.series, 0u);
    s.add("a", true, 20);
    EXPECT_EQ(s.won, 3u);
    EXPECT_EQ(s.lost, 1u);
    EXPECT_EQ(s.series, 1u);
    EXPECT_EQ(s.bestSeries, 2u);
    EXPECT_EQ(s.points, 80u);
    EXPECT_EQ(s.openWords, (Lines{"c"}));
    s.add("c", true, 10);
    EXPECT_TRUE(s.openWords.empty());
}

TEST(Statistics, TextIsReadBack) {
    Statistics s;
    s.add("harbour", true, 50);
    s.add("ice cream", false, 0);
    s.add("na\xC3\xAFve", false, 0);
    EXPECT_EQ(Statistics::fromText(s.toText()), s);
    EXPECT_EQ(Statistics::fromText(Statistics{}.toText()), Statistics{});
}

TEST(Statistics, DamagedTextIsRefused) {
    Statistics s;
    s.add("harbour", true, 50);
    s.add("lantern", false, 0);
    const std::string good = s.toText();
    for (std::size_t length = 0; length < good.size(); ++length) {
        EXPECT_FALSE(Statistics::fromText(good.substr(0, length))) << length;
    }
    const auto replaced = [&good](const std::string& from, const std::string& to) {
        std::string text = good;
        return text.replace(text.find(from), from.size(), to);
    };
    EXPECT_FALSE(Statistics::fromText(replaced("won 1", "won -1")));
    EXPECT_FALSE(Statistics::fromText(replaced("won 1", "won 99999999999999999999")));
    EXPECT_FALSE(Statistics::fromText(replaced("best 1", "best 5"))) << "more than all wins";
    EXPECT_FALSE(Statistics::fromText(replaced("open lantern", "open \xFF")));
    EXPECT_FALSE(Statistics::fromText(replaced("open lantern", "shut lantern")));
    EXPECT_FALSE(Statistics::fromText(good + "\n"));
}

TEST(StatisticsFile, IsKeptBetweenGames) {
    const ScratchDirectory scratch;
    const std::string directory = scratch.path("deep/below/hangman");
    {
        StatisticsFile file(directory);
        file.record("harbour", true, 40);
        file.record("lantern", false, 0);
        EXPECT_TRUE(file.takeMessages().empty());
        EXPECT_FALSE(file.failed());
    }
    StatisticsFile again(directory);
    EXPECT_EQ(again.statistics().won, 1u);
    EXPECT_EQ(again.statistics().points, 40u);
    EXPECT_EQ(again.statistics().openWords, (Lines{"lantern"}));
    std::size_t files = 0;
    for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(directory)) {
        ++files;
    }
    EXPECT_EQ(files, 1u) << "no temporary file is left";
}

TEST(StatisticsFile, TwoGamesAtTheSameTimeKeepBothResults) {
    const ScratchDirectory scratch;
    StatisticsFile first(scratch.path());
    StatisticsFile second(scratch.path());
    first.record("harbour", true, 10);
    second.record("lantern", true, 20);
    first.record("kettle", true, 30);
    EXPECT_EQ(StatisticsFile(scratch.path()).statistics().won, 3u);
    EXPECT_EQ(StatisticsFile(scratch.path()).statistics().points, 60u);
}

TEST(StatisticsFile, ManyProcessesLoseNothing) {
    const ScratchDirectory scratch;
    std::vector<pid_t> children;
    for (int i = 0; i < 4; ++i) {
        const pid_t child = fork();
        ASSERT_GE(child, 0);
        if (child == 0) {
            StatisticsFile file(scratch.path(), std::chrono::minutes(1));
            for (int k = 0; k < 10; ++k) {
                file.record("harbour", true, 10);
            }
            _exit(file.failed() ? 1 : 0);
        }
        children.push_back(child);
    }
    for (pid_t child : children) {
        int status = 0;
        ASSERT_EQ(waitpid(child, &status, 0), child);
        EXPECT_EQ(status, 0);
    }
    EXPECT_EQ(StatisticsFile(scratch.path()).statistics().won, 40u);
}

TEST(StatisticsFile, AGameThatHangsDoesNotStopThisOne) {
    const ScratchDirectory scratch;
    const int other = open(scratch.path().c_str(), O_RDONLY | O_DIRECTORY);
    ASSERT_GE(other, 0);
    ASSERT_EQ(flock(other, LOCK_EX), 0);
    StatisticsFile file(scratch.path(), std::chrono::milliseconds(20));
    file.record("harbour", true, 10);
    close(other);
    EXPECT_EQ(StatisticsFile(scratch.path()).statistics().won, 1u);
}

TEST(StatisticsFile, DamagedFileIsRenamedAndReported) {
    const ScratchDirectory scratch;
    for (int i = 1; i <= 3; ++i) {
        const std::string rubbish = "rubbish " + std::to_string(i);
        scratch.write("statistics.txt", rubbish);
        StatisticsFile file(scratch.path());
        const Lines messages = file.takeMessages();
        ASSERT_EQ(messages.size(), 1u);
        EXPECT_NE(messages[0].find("damaged"), std::string::npos);
        EXPECT_FALSE(file.failed());
        EXPECT_EQ(file.statistics(), Statistics{});
        EXPECT_EQ(scratch.read("statistics.txt.damaged-" + std::to_string(i)), rubbish);
        file.record("harbour", true, 10);
    }
    EXPECT_EQ(StatisticsFile(scratch.path()).statistics().won, 1u);
}

TEST(StatisticsFile, KilledGamesLeaveAtMostOneFileBehind) {
    const ScratchDirectory scratch;
    for (int i = 0; i < 3; ++i) {
        const pid_t child = fork();
        ASSERT_GE(child, 0);
        if (child == 0) {
            // The limit on the size of files ends the process with a signal in the middle of saving.
            const rlimit limit{10, 10};
            setrlimit(RLIMIT_FSIZE, &limit);
            const rlimit noCore{0, 0};
            setrlimit(RLIMIT_CORE, &noCore);
            std::signal(SIGXFSZ, SIG_DFL);
            StatisticsFile(scratch.path()).record("harbour", true, 10);
            _exit(0);
        }
        int status = 0;
        ASSERT_EQ(waitpid(child, &status, 0), child);
        ASSERT_TRUE(WIFSIGNALED(status)) << "the test itself works";
    }
    const auto files = [&] {
        return std::distance(std::filesystem::directory_iterator(scratch.path()), std::filesystem::directory_iterator());
    };
    EXPECT_EQ(files(), 1);
    StatisticsFile(scratch.path()).record("harbour", true, 10);
    EXPECT_EQ(files(), 1) << "only the statistics are left";
    EXPECT_EQ(StatisticsFile(scratch.path()).statistics().won, 1u);
}

TEST(StatisticsFile, DamageDuringAGameLosesNothing) {
    const ScratchDirectory scratch;
    StatisticsFile file(scratch.path());
    file.record("harbour", true, 10);
    scratch.write("statistics.txt", "rubbish");
    file.record("lantern", true, 10);
    const Lines messages = file.takeMessages();
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_NE(messages[0].find("counting goes on"), std::string::npos) << messages[0];
    EXPECT_EQ(StatisticsFile(scratch.path()).statistics().won, 2u);
}

TEST(StatisticsFile, HugeFileIsNotLoaded) {
    const ScratchDirectory scratch;
    scratch.write("statistics.txt", std::string(3 * 1024 * 1024, 'x'));
    StatisticsFile file(scratch.path());
    EXPECT_EQ(file.takeMessages().size(), 1u);
}

TEST(StatisticsFile, ProblemsAreReportedOnceAndTheGameGoesOn) {
    const ScratchDirectory scratch;
    StatisticsFile file(scratch.write("occupied", "a file, no directory") + "/hangman");
    file.record("harbour", true, 10);
    file.record("lantern", true, 10);
    EXPECT_TRUE(file.failed());
    EXPECT_EQ(file.takeMessages().size(), 1u);
    EXPECT_EQ(file.statistics().won, 2u);
}

TEST(StatisticsFile, ADirectoryInItsPlaceIsNotRemoved) {
    const ScratchDirectory scratch;
    std::filesystem::create_directories(scratch.path("statistics.txt/keep"));
    StatisticsFile file(scratch.path());
    file.record("harbour", true, 10);
    EXPECT_TRUE(file.failed());
    EXPECT_EQ(file.takeMessages().size(), 1u);
    EXPECT_TRUE(std::filesystem::exists(scratch.path("statistics.txt/keep")));
}

// A limit on the size of files behaves like a full disk in the middle of writing.
TEST(StatisticsFile, OldFileSurvivesAFullDisk) {
    const ScratchDirectory scratch;
    StatisticsFile(scratch.path()).record("harbour", true, 10);
    const std::string before = scratch.read("statistics.txt");
    const pid_t child = fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
        signal(SIGXFSZ, SIG_IGN);
        const rlimit limit{10, 10};
        setrlimit(RLIMIT_FSIZE, &limit);
        StatisticsFile file(scratch.path());
        file.record("lantern", true, 10);
        _exit(file.failed() && file.takeMessages().size() == 1 ? 0 : 1);
    }
    int status = 0;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    EXPECT_EQ(status, 0);
    EXPECT_EQ(scratch.read("statistics.txt"), before);
    std::size_t files = 0;
    for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(scratch.path())) {
        ++files;
    }
    EXPECT_EQ(files, 1u);
}

TEST(Places, FollowTheXdgDirectories) {
    const Environment home("HOME", "/home/somebody");
    {
        const Environment data("XDG_DATA_HOME", "/data");
        const Environment config("XDG_CONFIG_HOME", "/config");
        EXPECT_EQ(statisticsDirectory(), "/data/hangman");
        EXPECT_EQ(personalWordList(), "/config/hangman/words.csv");
    }
    for (const char* unusable : {static_cast<const char*>(nullptr), "", "relative/path"}) {
        const Environment data("XDG_DATA_HOME", unusable);
        const Environment config("XDG_CONFIG_HOME", unusable);
        EXPECT_EQ(statisticsDirectory(), "/home/somebody/.local/share/hangman");
        EXPECT_EQ(personalWordList(), "/home/somebody/.config/hangman/words.csv");
        const Environment noHome("HOME", nullptr);
        EXPECT_EQ(statisticsDirectory(), "");
        EXPECT_EQ(personalWordList(), "");
    }
}
