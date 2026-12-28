// Thousands of random keys, mixed with changes of the size and of the files by "another program".
#include <gtest/gtest.h>
#include <sys/stat.h>

#include <chrono>
#include <filesystem>
#include <random>
#include <set>

#include "support/app_rig.hpp"
#include "term/text.hpp"

namespace {

using test::AppRig;

class RandomUser {
public:
    explicit RandomUser(unsigned seed) : random_(seed) {
        rig.sandbox.directory("tree");
        rig.sandbox.directory("tree/deep");
        rig.sandbox.file("tree/deep/file");
        rig.sandbox.link("up", "..");
        rig.sandbox.link("out", "/");
        for (int count = 0; count < 12; ++count) change_something();
        rig.os->allow_only({rig.sandbox.path(), rig.sandbox.home()});
        rig.start();
    }

    unsigned pick(unsigned count) { return random_() % count; }

    std::string name() {
        static const std::vector<std::string> names = {"a",  "b",   "A",    ".c", "d e", "größe", "日本語.txt", "x\ny", "\xff\xfe", "-r",
                                                       "a2", "a10", "deep", "tree", std::string(255, 'n')};
        return names[pick(static_cast<unsigned>(names.size()))];
    }

    // A user who never confirms that something is deleted for good, and other programs that only add files.
    void be_careful() { careful_ = true; }

    void change_something() {
        const std::string chosen = name();
        const std::string directory = pick(3) == 0 && rig.sandbox.exists("tree/deep") ? "tree/" : "";
        const std::string path = directory + chosen;
        if (careful_) {
            const std::string number = std::to_string(contents.size());
            const std::string added = pick(2) == 0 ? path : directory + "new" + number;
            if (rig.sandbox.exists(added)) return;
            contents.push_back("content " + number);
            return rig.sandbox.file(added, contents.back());
        }
        if (rig.sandbox.exists(path)) {
            if (pick(2) == 0) rig.sandbox.remove(path);
            return;
        }
        switch (pick(6)) {
            case 0: rig.sandbox.directory(path); break;
            case 1: rig.sandbox.link(path, name()); break;
            case 2: rig.sandbox.pipe(path); break;
            default: rig.sandbox.file(path, std::string(pick(300), static_cast<char>(pick(256))));
        }
    }

    // One key, or something else that happens. Returns a description.
    std::string step() {
        static const std::vector<std::string> keys = {
            "j", "k", "j", "k", "l", "h", "g", "G", "~", "-", ".", "/", "n", "N", "f", " ", " ", "r", "u", "s", ":", "?", "\r", "\r",
            "\x1b", "\x1b", "\t", "\x7f", "y", "n", "R", "K", "c", "x", "\x1b[A", "\x1b[B", "\x1b[C", "\x1b[D", "\x1b[5~", "\x1b[6~",
            "\x1b[H", "\x1b[F", "\x1b[3~", "\x1bOP", "\x15", "\x17", "\xff", "ö", "日", "\x1b[200~pasted\ntext\x1b[201~", "\x1b[999;999Z"};
        static const std::vector<std::string> commands = {"rm",     "delete", "rename ", "cp ",    "mv ",       "mkdir ",  "touch ",
                                                          "cd ",    "chmod ", "sort ",   "set ",   "edit",      "shell",   "undo",
                                                          "help ",  "messages", "nonsense", "rename", "cp tree", "mv tree/deep", "cd .."};
        const unsigned what = pick(100);
        if (what < 4) {
            rig.resize(1 + static_cast<int>(pick(70)), 1 + static_cast<int>(pick(210)));
            return "size";
        }
        if (what < 10) {
            change_something();
            if (pick(2) == 0) rig.refresh();
            return "change";
        }
        if (what < 25) {
            std::string line = commands[pick(static_cast<unsigned>(commands.size()))];
            if (line.back() == ' ') line += name();
            if (rig.app->state().typing != ui::State::Typing::nothing) rig.keys("\x1b");
            rig.keys(":\x15\x1b[200~" + line + "\x1b[201~\r");
            if (rig.app->state().message && !rig.app->state().message->is_problem) ++successes;
            return ":" + line;
        }
        const std::string key = keys[pick(static_cast<unsigned>(keys.size()))];
        // Leaves the sandbox as little as possible: there is nothing to do outside.
        if (key == "l" && rig.selected() == "out") return "-";
        if (key == "y" && careful_) return "-";
        rig.keys(key);
        return key;
    }

    AppRig rig;
    int successes = 0;  // commands that did what they should
    std::vector<std::string> contents;  // of the files that were added carefully

private:
    bool careful_ = false;
    std::mt19937 random_;
};

// Four sequences, so that they can run side by side: 10000 keys altogether.
class RandomKeys : public testing::TestWithParam<unsigned> {};

TEST_P(RandomKeys, BreakNoRule) {
    RandomUser user(GetParam());
    std::string before;
    for (int step = 0; step < 2500; ++step) {
        const std::string what = user.step();
        before = (before + " | " + what).substr(before.size() > 300 ? before.size() - 300 : 0);
        ASSERT_FALSE(user.rig.app->ended()) << before;
        ASSERT_EQ(test::broken_rule(*user.rig.app, user.rig.draw()), "")
            << "step " << step << ": " << term::visible(before) << "\n" << user.rig.all();
    }
    EXPECT_GT(user.successes, 50) << "the keys have to lead to real actions";
}
INSTANTIATE_TEST_SUITE_P(Sequence, RandomKeys, testing::Values(1U, 2U, 3U, 4U));

// The same while every tenth system call fails.
TEST(RandomFaults, OfTheSystemBreakNoRule) {
    for (const unsigned seed : {11U, 12U}) {
        RandomUser user(seed);
        std::mt19937 random(seed);
        for (int step = 0; step < 1000; ++step) {
            constexpr int errors[] = {EIO, EACCES, ENOSPC, ENOENT, EMFILE, EROFS, ESTALE};
            user.rig.os->fail_at = user.rig.os->calls + 1 + static_cast<int>(random() % 10);
            user.rig.os->error = errors[random() % 7];
            const std::string what = user.step();
            ASSERT_FALSE(user.rig.app->ended());
            ASSERT_EQ(test::broken_rule(*user.rig.app, user.rig.draw()), "") << seed << " " << step << ": " << term::visible(what);
        }
    }
}

// The most important rule. Whatever the keys do and whatever fails, the content of every file is still somewhere: under its
// name, under another one, or in the trash.
class RandomActions : public testing::TestWithParam<unsigned> {};

TEST_P(RandomActions, LoseNoContent) {
    const unsigned kind = GetParam();
    RandomUser user(100 + kind);
    std::mt19937 random(kind);
    const bool faults = (kind & 1) != 0;
    user.rig.os->directories_are_file_systems = (kind & 2) != 0;
    user.rig.os->no_exclusive_rename = (kind & 4) != 0;
    user.rig.os->no_hard_links = (kind & 8) != 0;
    user.be_careful();
    std::string before;
    for (int step = 0; step < 1500; ++step) {
        if (faults) {
            constexpr int errors[] = {EIO, EACCES, ENOSPC, ENOENT, EMFILE, EROFS, ESTALE, EPERM, ENOTSUP};
            user.rig.os->fail_at = user.rig.os->calls + 1 + static_cast<int>(random() % 80);
            user.rig.os->error = errors[random() % 9];
        }
        before = (before + " | " + user.step()).substr(before.size() > 300 ? before.size() - 300 : 0);
        if (step % 10 != 0) continue;
        std::set<std::string> found;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(user.rig.sandbox.path("/"))) {
            if (std::filesystem::is_regular_file(entry.symlink_status())) found.insert(test::read_file(entry.path().string()));
        }
        for (const std::string& content : user.contents) {
            ASSERT_EQ(found.count(content), 1U) << content << " is lost, step " << step << ": " << term::visible(before);
        }
    }
    EXPECT_GT(user.contents.size(), 20U);
    EXPECT_GT(user.successes, 10) << "the keys have to lead to real actions";
}
INSTANTIATE_TEST_SUITE_P(Kind, RandomActions, testing::Range(0U, 16U));

}  // namespace
