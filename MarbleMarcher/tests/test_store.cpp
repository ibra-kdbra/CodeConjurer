// Records and settings on the disk, with everything that can go wrong there.
#include <fcntl.h>
#include <sys/file.h>
#include <gtest/gtest.h>

#include <signal.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>

#include "core/store.hpp"
#include "folder.hpp"
#include "level_texts.hpp"

namespace marble {
namespace {

using testing_files::contents;
using testing_files::Folder;

const std::vector<Level>& threeLevels() {
    static const std::vector<Level> levels = [] {
        std::vector<Level> made{testing_levels::plain(), testing_levels::moving(), testing_levels::plain()};
        made[2].sum = "00000000000000cc";
        return made;
    }();
    return levels;
}

Replay someRun(const Level& level, std::int64_t steps) {
    Replay run;
    run.levelNumber = 1;
    run.levelSum = level.sum;
    run.result = steps;
    run.add({Steering::ahead, 3}, steps);
    return run;
}

bool finish(Store& store, int number, std::int64_t steps) {
    const Level& level = threeLevels()[static_cast<std::size_t>(number - 1)];
    return store.finished(number, level, steps, someRun(level, steps));
}

std::optional<std::int64_t> best(const Store& store, int number) {
    return store.best(number, threeLevels()[static_cast<std::size_t>(number - 1)]);
}

// Runs `work` in another process and returns how it ended.
template <typename Work>
int inChild(Work work) {
    const pid_t child = fork();
    if (child == 0) {
        work();
        _exit(::testing::Test::HasFailure() ? 1 : 0);
    }
    int status = 0;
    waitpid(child, &status, 0);
    return status;
}

TEST(Store, KeepsTheBestTime) {
    const Folder folder;
    {
        Store store(folder / "data/below");
        EXPECT_FALSE(best(store, 1).has_value());
        EXPECT_TRUE(finish(store, 1, 500));
        EXPECT_FALSE(finish(store, 1, 600));
        EXPECT_FALSE(finish(store, 1, 500));
        EXPECT_TRUE(finish(store, 1, 400));
        EXPECT_TRUE(store.takeMessages().empty());
    }
    Store again(folder / "data/below");
    EXPECT_EQ(best(again, 1), 400);
    ASSERT_TRUE(again.bestRun(1, threeLevels()[0]).has_value());
    EXPECT_EQ(again.bestRun(1, threeLevels()[0])->result, 400);
    EXPECT_FALSE(again.bestRun(2, threeLevels()[1]).has_value());
}

TEST(Store, LevelsAreUnlockedOneAfterTheOther) {
    const Folder folder;
    Store store(folder.path());
    const auto& levels = threeLevels();
    EXPECT_TRUE(store.unlocked(1, levels));
    EXPECT_FALSE(store.unlocked(2, levels));
    EXPECT_FALSE(store.unlocked(3, levels));
    EXPECT_FALSE(store.unlocked(0, levels));
    EXPECT_FALSE(store.unlocked(99, levels));
    finish(store, 1, 300);
    EXPECT_TRUE(store.unlocked(2, levels));
    EXPECT_FALSE(store.unlocked(3, levels));
    finish(store, 3, 300);
    EXPECT_TRUE(store.unlocked(3, levels));
    EXPECT_FALSE(store.allFinished(levels));
    finish(store, 2, 300);
    EXPECT_TRUE(store.allFinished(levels));
}

TEST(Store, AChangedLevelStartsWithoutARecord) {
    const Folder folder;
    Store store(folder.path());
    finish(store, 1, 300);
    Level changed = threeLevels()[0];
    changed.sum = "ffffffffffffffff";
    EXPECT_FALSE(store.best(1, changed).has_value());
    EXPECT_FALSE(store.bestRun(1, changed).has_value());
    EXPECT_TRUE(store.finished(1, changed, 900, someRun(changed, 900)));
    EXPECT_EQ(store.best(1, changed), 900);
}

TEST(Store, SettingsComeBack) {
    const Folder folder;
    Settings settings;
    settings.music = 0;
    settings.mouse = 235;
    settings.inverted = true;
    settings.picture = 75;
    settings.calm = true;
    settings.keys.bind(Action::restart, place::q);
    Store(folder.path()).setSettings(settings);
    EXPECT_EQ(Store(folder.path()).settings(), settings);
    // Numbers as text: the file does not depend on the size of a pointer.
    EXPECT_NE(contents(folder / "settings.txt").find("\nmouse = 235\n"), std::string::npos);
}

TEST(Store, ValuesOutOfRangeAreLimited) {
    const Folder folder;
    testing_files::write(folder / "settings.txt",
                         "marblemarcher = 1\nmusic = 900\nsounds = -5\nmouse = 1\npicture = 3\nkey.ahead = 99999 0\nkey.left = x\n");
    testing_files::write(folder / "records.txt",
                         "marblemarcher = 1\nlevel.1.sum = " + threeLevels()[0].sum + "\nlevel.1.steps = 59\nlevel.2.sum = " +
                             threeLevels()[1].sum + "\nlevel.2.steps = 60\nlevel.3.sum = " + threeLevels()[2].sum +
                             "\nlevel.3.steps = 99999999999\n");
    Store store(folder.path());
    EXPECT_EQ(store.settings().music, 100);
    EXPECT_EQ(store.settings().sounds, 0);
    EXPECT_EQ(store.settings().mouse, 10);
    EXPECT_EQ(store.settings().picture, 25);
    EXPECT_EQ(store.settings().keys, Bindings());
    EXPECT_FALSE(best(store, 1).has_value());  // less than a second
    EXPECT_EQ(best(store, 2), 60);
    EXPECT_FALSE(best(store, 3).has_value());
    EXPECT_FALSE(finish(store, 1, 59));
}

TEST(Store, UnknownKeysAreKept) {
    const Folder folder;
    testing_files::write(folder / "records.txt", "marblemarcher = 1\nfuture = 12\nlevel.77.sum = ab\nlevel.77.steps = 100\n");
    Store store(folder.path());
    finish(store, 1, 300);
    const std::string text = contents(folder / "records.txt");
    EXPECT_NE(text.find("future = 12\n"), std::string::npos);
    EXPECT_NE(text.find("level.77.steps = 100\n"), std::string::npos);
    EXPECT_NE(text.find("level.1.steps = 300\n"), std::string::npos);
}

TEST(Store, ADamagedFileIsKeptUnderAnotherName) {
    const std::string garbage("\0\x01\xff no records\n", 14);
    for (const std::string& damaged : {garbage, std::string("level.1.steps = 300\n"), std::string("marblemarcher = 1\nbroken\n"),
                                       std::string()}) {
        const Folder folder;
        testing_files::write(folder / "records.txt", damaged);
        Store store(folder.path());
        const auto messages = store.takeMessages();
        ASSERT_EQ(messages.size(), 1u);
        EXPECT_NE(messages[0].find("records.txt.damaged-1"), std::string::npos) << messages[0];
        EXPECT_EQ(contents(folder / "records.txt.damaged-1"), damaged);
        EXPECT_TRUE(finish(store, 1, 300));
        EXPECT_EQ(best(Store(folder.path()), 1), 300);
        testing_files::write(folder / "records.txt", damaged);
        Store second(folder.path());
        EXPECT_EQ(contents(folder / "records.txt.damaged-2"), damaged);
    }
}

TEST(Store, AFileThatGetsDamagedWhilePlayingCostsNoRecord) {
    const Folder folder;
    Store store(folder.path());
    finish(store, 1, 300);
    testing_files::write(folder / "records.txt", "rubbish");
    finish(store, 2, 310);
    const Store again(folder.path());
    EXPECT_EQ(best(again, 1), 300);
    EXPECT_EQ(best(again, 2), 310);
}

TEST(Store, AFileOfANewerVersionIsNotTouched) {
    const Folder folder;
    const std::string text = "marblemarcher = 2\nsomething = else\n";
    testing_files::write(folder / "records.txt", text);
    Store store(folder.path());
    finish(store, 1, 300);
    EXPECT_EQ(contents(folder / "records.txt"), text);
    EXPECT_FALSE(store.takeMessages().empty());
    EXPECT_EQ(best(store, 1), 300);  // for this session
}

TEST(Store, SaysThatAFileIsTooLarge) {
    const Folder folder;
    const std::string huge = "marblemarcher = 1\n" + std::string(2 * 1024 * 1024, '#');
    testing_files::write(folder / "records.txt", huge);
    Store store(folder.path());
    const auto messages = store.takeMessages();
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_NE(messages[0].find("too large"), std::string::npos) << messages[0];
    EXPECT_EQ(messages[0].find("expected"), std::string::npos) << messages[0];
    EXPECT_EQ(contents(folder / "records.txt.damaged-1"), huge);
}

// The run is written under the same lock as the record: a game that cannot get it writes neither.
TEST(Store, NoRunIsWrittenWithoutTheLock) {
    const Folder folder;
    Store store(folder.path());
    const int lock = open((folder / "lock").c_str(), O_CREAT | O_RDWR, 0644);
    ASSERT_GE(lock, 0);
    ASSERT_EQ(flock(lock, LOCK_EX), 0);
    finish(store, 1, 300);
    close(lock);
    EXPECT_FALSE(store.takeMessages().empty());
    EXPECT_FALSE(std::filesystem::exists(folder / "best-run-1.replay"));
    EXPECT_FALSE(std::filesystem::exists(folder / "records.txt"));
}

// Like a full disk: no file may grow beyond a few bytes.
TEST(Store, AFullDiskLeavesTheOldRecords) {
    const Folder folder;
    {
        Store store(folder.path());
        finish(store, 1, 300);
        finish(store, 2, 400);
    }
    const std::string before = contents(folder / "records.txt");
    const int status = inChild([&] {
        signal(SIGXFSZ, SIG_IGN);
        const rlimit limit{40, 40};
        setrlimit(RLIMIT_FSIZE, &limit);
        Store store(folder.path());
        finish(store, 1, 200);
        const auto messages = store.takeMessages();
        if (messages.empty() || messages[0].find("Not saved") == std::string::npos) _exit(2);
        if (best(store, 1) != 200) _exit(3);
    });
    EXPECT_EQ(status, 0);
    EXPECT_EQ(contents(folder / "records.txt"), before);
    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder.path())) {
        ++files;
        EXPECT_EQ(entry.path().string().find(".new-"), std::string::npos) << entry.path();
    }
    EXPECT_EQ(files, 4);  // lock, records, two runs
}

TEST(Store, AFolderThatCannotBeWritten) {
    const Folder folder;
    testing_files::write(folder / "file", "in the way");
    Store store((folder / "file") + "/data");
    EXPECT_FALSE(store.saving());
    ASSERT_EQ(store.takeMessages().size(), 1u);
    EXPECT_TRUE(finish(store, 1, 300));
    EXPECT_EQ(best(store, 1), 300);
    EXPECT_TRUE(store.takeMessages().empty());  // it is said once

    if (geteuid() == 0) GTEST_SKIP() << "root may write everywhere";
    const std::string closed = folder / "closed";
    std::filesystem::create_directory(closed);
    chmod(closed.c_str(), 0555);
    Store readOnly(closed);
    EXPECT_FALSE(readOnly.saving());
    EXPECT_EQ(readOnly.takeMessages().size(), 1u);
    chmod(closed.c_str(), 0755);
}

TEST(Store, WithoutHomeThereIsNoFolder) {
    const int status = inChild([] {
        unsetenv("HOME");
        unsetenv("XDG_DATA_HOME");
        if (!usualDataFolder().empty()) _exit(2);
        setenv("HOME", "", 1);
        if (!usualDataFolder().empty()) _exit(3);
        setenv("HOME", "/home/somebody", 1);
        if (usualDataFolder() != "/home/somebody/.local/share/marblemarcher") _exit(4);
        setenv("XDG_DATA_HOME", "relative/path", 1);  // to be ignored
        if (usualDataFolder() != "/home/somebody/.local/share/marblemarcher") _exit(5);
        setenv("XDG_DATA_HOME", "/data", 1);
        if (usualDataFolder() != "/data/marblemarcher") _exit(6);
    });
    EXPECT_EQ(status, 0);
    Store store("");
    EXPECT_FALSE(store.saving());
    EXPECT_TRUE(finish(store, 1, 300));
    store.setSettings({});
    EXPECT_TRUE(store.takeMessages().empty());
}

TEST(Store, TheFasterOfTwoGamesWins) {
    const Folder folder;
    Store first(folder.path());
    Store second(folder.path());
    finish(first, 1, 300);
    finish(first, 2, 500);
    finish(second, 1, 350);  // slower than the other game, which this one does not know yet
    finish(second, 2, 450);
    finish(second, 3, 700);
    EXPECT_EQ(best(second, 1), 300);
    const Store after(folder.path());
    EXPECT_EQ(best(after, 1), 300);
    EXPECT_EQ(best(after, 2), 450);
    EXPECT_EQ(best(after, 3), 700);
    EXPECT_EQ(after.bestRun(1, threeLevels()[0])->result, 300);
}

TEST(Store, ManyProcessesAtOnceLoseNothing) {
    const Folder folder;
    std::vector<pid_t> children;
    for (int process = 0; process < 3; ++process) {
        const pid_t child = fork();
        if (child == 0) {
            Store store(folder.path());
            // Every process improves the time of its own level again and again.
            for (int i = 0; i < 25; ++i) finish(store, process + 1, 1000 - i);
            _exit(store.takeMessages().empty() ? 0 : 1);
        }
        children.push_back(child);
    }
    for (const pid_t child : children) {
        int status = 0;
        waitpid(child, &status, 0);
        EXPECT_EQ(status, 0);
    }
    const Store after(folder.path());
    for (int number = 1; number <= 3; ++number) EXPECT_EQ(best(after, number), 976);
}

TEST(Store, AKilledGameHasSavedItsRecord) {
    const Folder folder;
    const int status = inChild([&] {
        Store store(folder.path());
        finish(store, 1, 321);
        kill(getpid(), SIGKILL);
    });
    EXPECT_TRUE(WIFSIGNALED(status));
    EXPECT_EQ(best(Store(folder.path()), 1), 321);
}

// Killed at any moment while it writes, there is always one complete file.
TEST(Store, AGameKilledWhileWritingLeavesACompleteFile) {
    for (int round = 0; round < 12; ++round) {
        const Folder folder;
        {
            Store store(folder.path());
            finish(store, 2, 900);
        }
        const pid_t child = fork();
        if (child == 0) {
            Store store(folder.path());
            for (int i = 0;; ++i) finish(store, 1, std::max(5000 - i, 100));
        }
        usleep(static_cast<useconds_t>(3000 + round * 1700));
        kill(child, SIGKILL);
        int status = 0;
        waitpid(child, &status, 0);
        Store after(folder.path());
        EXPECT_TRUE(after.takeMessages().empty());
        EXPECT_EQ(best(after, 2), 900);
    }
}

TEST(Store, PracticeReadsButNeverWrites) {
    const Folder folder;
    {
        Store store(folder.path());
        finish(store, 1, 300);
    }
    const std::string before = contents(folder / "records.txt");
    Store practice(folder.path(), Store::Access::readOnly);
    EXPECT_EQ(best(practice, 1), 300);
    EXPECT_FALSE(practice.saving());
    finish(practice, 1, 200);
    Settings settings;
    settings.music = 1;
    practice.setSettings(settings);
    EXPECT_EQ(practice.settings().music, 1);  // for this session
    EXPECT_EQ(contents(folder / "records.txt"), before);
    EXPECT_FALSE(std::filesystem::exists(folder / "settings.txt"));
    Store nowhere(folder / "not-there", Store::Access::readOnly);
    EXPECT_FALSE(std::filesystem::exists(folder / "not-there"));
}

}  // namespace
}  // namespace marble
