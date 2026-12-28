// The picture, compared cell by cell in memory.
#include "ui/view.hpp"

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <random>

#include "support/app_rig.hpp"
#include "term/text.hpp"

namespace {

using test::AppRig;
using Lines = std::vector<std::string>;

struct Picture : AppRig, testing::Test {
    Picture() {
        setenv("TZ", "UTC", 1);
        tzset();
    }
    void at(const std::string& name, time_t time) {
        const timespec times[2] = {{time, 0}, {time, 0}};
        utimensat(AT_FDCWD, sandbox.path(name).c_str(), times, AT_SYMLINK_NOFOLLOW);
    }
};

TEST_F(Picture, ThreeColumns) {
    sandbox.directory("notes");
    sandbox.file("notes/a10.txt");
    sandbox.file("notes/a2.txt");
    sandbox.file("run.sh", "echo\n", 0755);
    sandbox.link("link", "notes");
    sandbox.link("lost", "nowhere");
    sandbox.pipe("pipe");
    sandbox.file(".config");
    settings.home = sandbox.path("/");  // so the path does not depend on the name of the sandbox
    rows = 9;
    columns = 62;
    start({}, "notes");
    EXPECT_EQ(lines(), (Lines{
                           "~/work  3/6",
                           " home/              │ link@              │ a2.txt",
                           " outside            │ lost@!             │ a10.txt",
                           " work/              │ notes/             │",
                           "                    │ pipe|              │",
                           "                    │ run.sh*            │",
                           "                    │ .config            │",
                           "                    │                    │",
                           lines().back(),
                       }));
    EXPECT_EQ(lines().back().find("drwxr-xr-x "), 0U);
}

TEST_F(Picture, ColoursAndTheSelection) {
    sandbox.directory("d");
    sandbox.file("f");
    sandbox.link("lost", "nowhere");
    sandbox.file("x", "", 0755);
    rows = 8;
    columns = 30;
    start({}, "f");
    keys(" ");
    EXPECT_EQ(styled_line(1), "{1c} d/{}");
    EXPECT_EQ(styled_line(2), "{17}+f");
    EXPECT_EQ(styled_line(3), "{r} lost@!{}");
    EXPECT_EQ(styled_line(4), "{g} x*{}");
    keys("k");
    EXPECT_EQ(styled_line(1), "{17c} d/");
    for (int column = 0; column < columns; ++column) EXPECT_TRUE(draw().at(1, column).style.reverse) << "over the whole width";
    EXPECT_EQ(styled_line(2), "{1}+f{}");
}

TEST_F(Picture, SomeColumnsAreLeftOutIfThereIsNoRoom) {
    sandbox.directory("d");
    sandbox.file("d/preview");
    rows = 20;
    columns = 60;
    start();
    EXPECT_TRUE(shows("work/") && shows("preview"));
    resize(20, 59);
    EXPECT_TRUE(!shows("work/") && shows("preview"));
    resize(20, 40);
    EXPECT_TRUE(shows("preview"));
    resize(20, 39);
    EXPECT_TRUE(!shows("preview") && shows("d/"));
    resize(3, 10);
    EXPECT_TRUE(shows("d/"));
    resize(3, 9);
    EXPECT_EQ(lines(), (Lines{"Too small", "", ""}));
    resize(2, 80);
    EXPECT_EQ(line(0), "Too small");
    resize(1, 1);
    EXPECT_EQ(lines(), Lines{"T"});
}

TEST_F(Picture, DetailsOfTheEntry) {
    sandbox.file("a", std::string(1536, 'x'), 0644);
    at("a", 1715954580);
    sandbox.link("b", "../data/list.csv");
    sandbox.link("c", "a");
    start();
    columns = 120;
    resize(24, 120);
    const std::string owner = last_line().substr(11, last_line().find(" 1.5K") - 11);
    EXPECT_EQ(last_line(), "-rw-r--r-- " + owner + " 1.5K 2024-05-17 14:03");
    command("set bytes");
    keys("k");
    EXPECT_EQ(last_line(), "-rw-r--r-- " + owner + " 1536 2024-05-17 14:03");
    keys("j");
    EXPECT_EQ(last_line(), "lrwxrwxrwx " + owner + " -> ../data/list.csv (missing)");
    keys("j");
    EXPECT_EQ(last_line(), "lrwxrwxrwx " + owner + " -> a");
}

TEST(LinksThatCannotBeFollowed, ShowTheReasonEverywhere) {
    const test::Unprivileged user;
    if (!user.problem.empty()) GTEST_SKIP() << user.problem;
    AppRig rig;
    rig.sandbox.directory("closed");
    rig.sandbox.file("closed/f", "content of the file\n");
    rig.sandbox.link("link", "closed/f");
    rig.columns = 160;
    rig.start({}, "link");
    EXPECT_TRUE(rig.shows("content of the file"));
    // Neither the link nor the directory that contains it has changed, only what is known about the target.
    chmod(rig.sandbox.path("closed").c_str(), 0);
    rig.refresh();
    EXPECT_NE(rig.last_line().find(" -> closed/f (Permission denied)"), std::string::npos) << rig.last_line();
    EXPECT_TRUE(rig.shows("target: Permission denied")) << rig.all();
    EXPECT_FALSE(rig.shows("missing"));
    rig.keys("l");
    EXPECT_EQ(rig.last_line(), "open \"link\": the target \"closed/f\": Permission denied");
    chmod(rig.sandbox.path("closed").c_str(), 0755);
    rig.sandbox.remove("closed/f");
    rig.refresh();
    EXPECT_TRUE(rig.shows("the target is missing")) << rig.all();
    rig.keys("l");
    EXPECT_EQ(rig.last_line(), "open \"link\": the target \"closed/f\" is missing");
    rig.sandbox.link("closed/f", "../link");
    rig.refresh();
    EXPECT_TRUE(rig.shows("target: Too many levels of symbolic links")) << rig.all();
    rig.keys("l");
    EXPECT_EQ(rig.last_line(), "open \"link\": the target \"closed/f\": Too many levels of symbolic links");
    EXPECT_TRUE(rig.programs.empty());
}

TEST_F(Picture, LongNamesStayInTheirLineAndKeepTheEnding) {
    sandbox.file("a-very-long-name-that-does-not-fit-into-the-column.txt");
    sandbox.file(std::string(85, 'x') + "日本語日本語日本語日本語");
    sandbox.file("line\nbreak\x1b[31m");
    columns = 60;
    rows = 6;
    start();
    EXPECT_NE(line(1).find("a-very-long-n….txt"), std::string::npos) << line(1);
    EXPECT_TRUE(shows("line␊break␛[31m")) << all();
    EXPECT_EQ(browser().count(), 3U);
    EXPECT_EQ(test::broken_rule(*app, draw()), "");
}

TEST_F(Picture, EmptyUnreadableAndHidden) {
    sandbox.directory("d");
    start("d");
    EXPECT_TRUE(shows(" (empty)"));
    keys("h");
    EXPECT_TRUE(shows(" (empty)")) << "the preview says the same";
    sandbox.file("d/.x");
    keys(".l");
    EXPECT_TRUE(shows("(only hidden entries)"));
    keys("h.");
    os->broken = {"list"};
    os->error = EACCES;
    keys("l");
    EXPECT_TRUE(shows("Permission denied"));
}

TEST_F(Picture, PreviewOfText) {
    sandbox.file("a", "one\n\ttab\nab\ttab\n\x1b[2Jevil\r\nlong " + std::string(200, 'x') + "\ncaf\xe9\n");
    columns = 60;
    start();
    const auto preview = [&](int row) { return line(row).substr(line(row).rfind("│") + 3); };
    EXPECT_EQ(preview(1), " one");
    EXPECT_EQ(preview(2), "         tab");
    EXPECT_EQ(preview(3), " ab      tab");
    EXPECT_EQ(preview(4), " ␛[2Jevil");
    EXPECT_EQ(preview(5), " long xxxxxxxxxxxxx…");
    EXPECT_EQ(preview(6), " caf\uFFFD");
}

TEST_F(Picture, PreviewOfOtherThings) {
    sandbox.file("binary", std::string("\x7f" "ELF\0\x01 hello", 12));
    sandbox.link("link", "text");
    sandbox.pipe("pipe");
    sandbox.file("text", "content\n");
    sandbox.file("void", "");
    columns = 100;
    start();
    const auto preview = [&](int row) { return line(row).substr(line(row).rfind("│") + 3); };
    EXPECT_EQ(preview(1), " binary file, 12");
    EXPECT_EQ(preview(2), " 000000 7f 45 4c 46 .ELF");
    EXPECT_EQ(preview(3), " 000004 00 01 20 68 .. h");
    keys("j");
    EXPECT_EQ(preview(1), " -> text");
    EXPECT_EQ(preview(2), " content");
    keys("j");
    EXPECT_EQ(preview(1), " (pipe)");
    keys("j");
    EXPECT_EQ(preview(1), " content");
    keys("j");
    EXPECT_EQ(preview(1), " (empty)");
}

TEST_F(Picture, TheQuestionShowsItsAnswersAtEverySize) {
    sandbox.file("a-long-name-of-a-file");
    sandbox.file("b");
    start();
    command("rename b");
    for (int width = 10; width < 130; ++width) {
        resize(10, width);
        const std::string text = last_line();
        EXPECT_TRUE(text.find("[r/k/C]") != std::string::npos || text.find("[r]eplace, [k]eep both, [c]ancel") != std::string::npos) << text;
    }
    keys("c");
    command("delete");
    for (int width = 10; width < 130; ++width) {
        resize(10, width);
        EXPECT_NE(last_line().find("[y/N]"), std::string::npos);
    }
}

TEST_F(Picture, LongNamesDoNotPushAwayTheReasonOrTheConsequence) {
    const std::string name(200, 'n');
    sandbox.file(name);
    start();
    command("rename " + std::string(300, 'x'));
    EXPECT_EQ(term::width_of(last_line()), columns);
    EXPECT_EQ(last_line().substr(0, 10), "rename \"nn");
    EXPECT_NE(last_line().find("…"), std::string::npos);
    EXPECT_NE(last_line().find("xx\": File name too long"), std::string::npos) << last_line();
    command("delete");
    EXPECT_EQ(last_line().substr(0, 10), "Delete \"nn");
    EXPECT_NE(last_line().find("for good? This cannot be taken back. [y/N]"), std::string::npos) << last_line();
    keys("n");
    command("messages");
    std::string all;
    for (int row = 1; row + 1 < rows; ++row) all += line(row);
    EXPECT_NE(all.find(std::string(300, 'x')), std::string::npos) << "the whole message can still be read";
}

TEST_F(Picture, MarksOfTheState) {
    sandbox.file("a");
    settings.is_root = true;
    settings.read_only = true;
    settings.home = sandbox.path("/");
    start();
    keys(" ");
    EXPECT_EQ(line(0), "~/work  1/1  [root]  [read-only]  1 marked");
    resize(24, 25);
    EXPECT_EQ(line(0), "~/work  1/1  [root]") << "the position is more important";
    sandbox.directory("a-directory-with-a-long-name");
    start("a-directory-with-a-long-name");
    resize(24, 20);
    EXPECT_EQ(line(0), "…th-a-long-name  0/0") << "the end of the path says more";
}

TEST_F(Picture, TheParentShowsWhereWeAre) {
    for (int index = 10; index < 60; ++index) sandbox.directory("d" + std::to_string(index));
    sandbox.directory(".hidden");
    rows = 12;
    start("d40");
    EXPECT_TRUE(shows("d40/"));
    int underlined = 0;
    for (int row = 0; row < rows; ++row) underlined += styled_line(row).find("{14c} d40/") != std::string::npos;
    EXPECT_EQ(underlined, 1);
    keys(".");
    start(".hidden");
    keys(".");
    EXPECT_TRUE(shows(".hidden/")) << "also if it is hidden";
}

TEST(Pages, LinesAreBrokenAtSpaces) {
    EXPECT_EQ(ui::wrapped({"one two three"}, 7), (Lines{"one two", "three"}));
    EXPECT_EQ(ui::wrapped({"abcdefgh"}, 3), (Lines{"abc", "def", "gh"}));
    EXPECT_EQ(ui::wrapped({"", "日本語"}, 3), (Lines{"", "日", "本", "語"}));
    EXPECT_EQ(ui::wrapped({"日本"}, 1), Lines{"日本"});
    EXPECT_EQ(ui::wrapped({"  indented text"}, 10), (Lines{"  indented", "text"}));
    EXPECT_EQ(ui::wrapped({}, 10), Lines{});
}

// Random lists in all sizes of the specification and some more.
TEST(Rules, HoldInEverySize) {
    const std::vector<std::string> pieces = {"a", "Z", "9", ".", " ", "-", "ö", "日", "\xff", "\n", "\x1b[7m", "e\xCC\x81", "👩‍👧", "\u202e", "%s", ".tar.gz"};
    std::mt19937 random(12);
    for (int round = 0; round < 12; ++round) {
        AppRig rig;
        const unsigned count = round == 0 ? 0 : 1 + random() % 60;
        for (unsigned entry = 0; entry < count; ++entry) {
            std::string name;
            for (unsigned length = 1 + random() % 40; length > 0; --length) name += pieces[random() % pieces.size()];
            name.resize(std::min<std::size_t>(name.size(), 255));
            if (name == "." || name == "..") continue;
            if (rig.sandbox.exists(name)) continue;
            switch (random() % 5) {
                case 0: rig.sandbox.directory(name); break;
                case 1: rig.sandbox.link(name, name + "x"); break;
                case 2: rig.sandbox.file(name, std::string(random() % 100, static_cast<char>(random()))); break;
                default: rig.sandbox.file(name, name + "\n\t" + name); break;
            }
        }
        rig.start();
        for (const auto& [rows, columns] : std::vector<std::pair<int, int>>{
                 {60, 200}, {30, 120}, {24, 80}, {20, 59}, {10, 39}, {3, 10}, {2, 9}, {1, 1}, {5, 61}, {4, 41}, {3, 11}}) {
            rig.resize(rows, columns);
            for (int step = 0; step < 6; ++step) {
                rig.keys(std::string(1, "jGkg j"[step]));
                ASSERT_EQ(test::broken_rule(*rig.app, rig.draw()), "") << rows << " x " << columns << "\n" << rig.all();
            }
        }
        if (round == 1) {
            rig.resize(500, 2000);
            EXPECT_EQ(test::broken_rule(*rig.app, rig.draw()), "");
        }
    }
}

}  // namespace
