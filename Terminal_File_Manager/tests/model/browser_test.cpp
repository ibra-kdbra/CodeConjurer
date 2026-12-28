// Walking through directories: the selection belongs to an entry, whatever happens around it.
#include "model/browser.hpp"

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <functional>
#include <random>

#include "support/sandbox.hpp"
#include "support/special_os.hpp"

namespace {

using model::Browser;
using test::Sandbox;
using Names = std::vector<std::string>;

Names names_in(const Browser& browser) {
    Names names;
    for (std::size_t index = 0; index < browser.count(); ++index) names.push_back(browser.entry(index).name);
    return names;
}
std::string selected_in(const Browser& browser) { return browser.selected() ? browser.selected()->name : "<none>"; }

// Why the system refused it; 0 if it did not.
int error_of(const std::function<void()>& action) {
    try {
        action();
    } catch (const files::Failure& failure) {
        return failure.error;
    }
    return 0;
}

// Lets the time of a directory look old, so that the browser may rely on it.
void age(const std::string& path) {
    const timespec times[2] = {{1000000000, 0}, {1000000000, 0}};
    ASSERT_EQ(utimensat(AT_FDCWD, path.c_str(), times, AT_SYMLINK_NOFOLLOW), 0);
}

struct Rig {
    Rig() : browser(os, {}, true) {}
    void refresh() {
        notice.clear();
        browser.refresh(notice);
    }
    const Sandbox sandbox;
    test::SpecialOs os;
    Browser browser;
    std::string notice;
};

TEST(Browsing, IntoADirectoryAndBack) {
    Rig rig;
    rig.sandbox.directory("a");
    rig.sandbox.directory("m");
    rig.sandbox.file("m/one");
    rig.sandbox.file("m/two");
    rig.sandbox.file("z");
    rig.browser.go(rig.sandbox.place());
    EXPECT_EQ(names_in(rig.browser), (Names{"a", "m", "z"}));
    rig.browser.move(1);
    rig.browser.enter_selected();
    EXPECT_EQ(rig.browser.here().path, rig.sandbox.path("m"));
    rig.browser.move(1);
    rig.browser.leave();
    EXPECT_EQ(selected_in(rig.browser), "m") << "the directory from which we come";
    rig.browser.enter_selected();
    EXPECT_EQ(selected_in(rig.browser), "two") << "the position is remembered";
    rig.browser.go_back();
    EXPECT_EQ(rig.browser.here().path, rig.sandbox.path());
    rig.browser.go_back();
    EXPECT_EQ(rig.browser.here().path, rig.sandbox.path("m"));
}

TEST(Browsing, UpToTheTopAndNoFurther) {
    Rig rig;
    rig.browser.go(rig.sandbox.place());
    for (int step = 0; step < 50; ++step) {
        const std::string before = files::name_of(rig.browser.here().path);
        rig.browser.leave();
        if (!before.empty()) {
            EXPECT_EQ(selected_in(rig.browser), before);
        }
    }
    EXPECT_EQ(rig.browser.here().path, "/");
    EXPECT_TRUE(rig.browser.parent_entries().empty());
}

TEST(Browsing, MovingStopsAtTheEnds) {
    Rig rig;
    rig.browser.go(rig.sandbox.place());
    EXPECT_EQ(rig.browser.count(), 0U);
    rig.browser.move(1);
    EXPECT_EQ(rig.browser.position(), 0U);
    rig.browser.move(-1);
    rig.browser.move_to(7);
    rig.browser.toggle_mark();
    rig.browser.fit(10);
    rig.browser.enter_selected();
    EXPECT_EQ(rig.browser.selected(), nullptr);
    EXPECT_EQ(rig.browser.position(), 0U);
    EXPECT_TRUE(rig.browser.targets().empty());
    for (const char* name : {"a", "b", "c"}) rig.sandbox.file(name);
    rig.refresh();
    rig.browser.move(100);
    EXPECT_EQ(selected_in(rig.browser), "c");
    rig.browser.move(-100);
    EXPECT_EQ(selected_in(rig.browser), "a");
    rig.browser.move_to(rig.browser.count());
    EXPECT_EQ(selected_in(rig.browser), "c");
}

TEST(Selection, StaysOnItsEntryWhenTheListChanges) {
    Rig rig;
    for (const char* name : {"b", "d", "f"}) rig.sandbox.file(name);
    rig.browser.go(rig.sandbox.place(), "d");
    rig.sandbox.file("a");
    rig.sandbox.file("c");
    rig.sandbox.remove("f");
    rig.refresh();
    EXPECT_EQ(names_in(rig.browser), (Names{"a", "b", "c", "d"}));
    EXPECT_EQ(selected_in(rig.browser), "d");
    rig.browser.set_order({files::SortBy::name, true, false});
    EXPECT_EQ(names_in(rig.browser), (Names{"d", "c", "b", "a"}));
    EXPECT_EQ(selected_in(rig.browser), "d");
    rig.browser.set_filter("B");
    EXPECT_EQ(selected_in(rig.browser), "b");
    rig.browser.set_filter("");
    EXPECT_EQ(selected_in(rig.browser), "b");
}

// For a moment the directory cannot be read, for example because there are too many open files. The next command must not
// meet another entry than the one that was selected before.
TEST(Selection, SurvivesAMomentWithoutTheList) {
    Rig rig;
    for (const char* name : {"a", "b", "c"}) rig.sandbox.file(name);
    rig.browser.go(rig.sandbox.place(), "c");
    rig.browser.toggle_mark();
    rig.os.broken = {"list"};
    rig.refresh();
    EXPECT_EQ(rig.browser.count(), 0U);
    EXPECT_NE(rig.browser.error(), 0);
    EXPECT_TRUE(rig.browser.targets().empty());
    rig.refresh();
    rig.os.broken.clear();
    rig.refresh();
    EXPECT_EQ(selected_in(rig.browser), "c");
    EXPECT_EQ(rig.browser.targets(), Names{"c"});
    rig.browser.unmark("c");
    EXPECT_EQ(rig.browser.targets(), Names{"c"});
}

TEST(Selection, GoesToTheNextEntryWhenItsOwnDisappears) {
    Rig rig;
    for (const char* name : {"a", "b", "c", "d", "e"}) rig.sandbox.file(name);
    rig.browser.go(rig.sandbox.place(), "c");
    rig.sandbox.remove("c");
    rig.refresh();
    EXPECT_EQ(selected_in(rig.browser), "d");
    rig.sandbox.remove("d");
    rig.sandbox.remove("e");
    rig.refresh();
    EXPECT_EQ(selected_in(rig.browser), "b") << "at the end the one before";
    rig.sandbox.remove("b");
    rig.sandbox.file("x");
    rig.sandbox.file("y");
    rig.refresh();
    EXPECT_EQ(selected_in(rig.browser), "a") << "and not one that is new";
    rig.sandbox.remove("x");
    rig.sandbox.remove("y");
    rig.sandbox.file("b");
    rig.refresh();
    rig.sandbox.remove("a");
    rig.sandbox.remove("b");
    rig.refresh();
    EXPECT_EQ(rig.browser.selected(), nullptr);
    rig.sandbox.file("new");
    rig.refresh();
    EXPECT_EQ(selected_in(rig.browser), "new");
}

TEST(Selection, HiddenEntriesComeAndGo) {
    Rig rig;
    rig.sandbox.file("a");
    rig.sandbox.file(".b");
    rig.browser.go(rig.sandbox.place(), ".b");
    rig.browser.toggle_mark();
    rig.browser.show_hidden(false);
    EXPECT_EQ(names_in(rig.browser), Names{"a"});
    EXPECT_EQ(rig.browser.total_count(), 2U);
    EXPECT_EQ(rig.browser.targets(), Names{"a"}) << "nothing invisible stays marked";
    rig.browser.show_hidden(true);
    EXPECT_EQ(names_in(rig.browser), (Names{"a", ".b"}));
    EXPECT_EQ(rig.browser.mark_count(), 0U);
}

TEST(Marks, AreTheTargetsOfACommand) {
    Rig rig;
    for (const char* name : {"a", "b", "c", "d"}) rig.sandbox.file(name);
    rig.browser.go(rig.sandbox.place(), "d");
    rig.browser.toggle_mark();
    rig.browser.move_to(1);
    rig.browser.toggle_mark();
    rig.browser.move_to(2);
    EXPECT_EQ(rig.browser.targets(), (Names{"b", "d"})) << "in the order of the list, without the selected one";
    rig.sandbox.remove("d");
    rig.refresh();
    EXPECT_EQ(rig.browser.targets(), Names{"b"});
    rig.browser.set_filter("c");
    EXPECT_EQ(rig.browser.targets(), Names{"c"});
    rig.browser.set_filter("");
    rig.browser.toggle_mark();
    rig.browser.toggle_mark();
    EXPECT_EQ(rig.browser.mark_count(), 0U);
}

TEST(Scrolling, KeepsANeighbourOnBothSidesVisible) {
    Rig rig;
    for (int index = 100; index < 160; ++index) rig.sandbox.file(std::to_string(index), "");
    rig.browser.go(rig.sandbox.place());
    std::mt19937 random(5);
    for (int step = 0; step < 3000; ++step) {
        const std::size_t height = 1 + random() % 70;
        if (random() % 3 == 0) rig.browser.move_to(random() % 80);
        else rig.browser.move(static_cast<long long>(random() % 21) - 10);
        rig.browser.fit(height);
        const std::size_t position = rig.browser.position();
        const std::size_t top = rig.browser.top();
        ASSERT_LE(top, position);
        ASSERT_LT(position, top + height);
        if (height >= 3) {
            ASSERT_TRUE(position == 0 || top < position);
            ASSERT_TRUE(position + 1 == rig.browser.count() || position + 1 < top + height);
        }
        ASSERT_TRUE(height < 60 ? top + height <= 60 : top == 0) << "empty lines at the end";
    }
}

// Such a directory would be a trap: some can be read, but nothing in them can be used, and there is no way back.
TEST(Browsing, NoWayLeadsToADirectoryThatMayNotBeEntered) {
    const test::Unprivileged user;
    if (!user.problem.empty()) GTEST_SKIP() << user.problem;
    Rig rig;
    rig.sandbox.directory("closed");
    rig.sandbox.directory("closed/inner");
    rig.sandbox.file("closed/inner/a");
    rig.sandbox.file("closed/inner/b");
    const std::string closed = rig.sandbox.path("closed");
    const std::string inner = rig.sandbox.path("closed/inner");
    for (const mode_t mode : {0, 0400, 0600}) {
        SCOPED_TRACE(mode);
        chmod(closed.c_str(), 0755);
        rig.browser.go(closed);
        rig.browser.go(inner, "b");
        rig.browser.toggle_mark();
        chmod(closed.c_str(), mode);
        EXPECT_EQ(error_of([&] { rig.browser.leave(); }), EACCES);
        EXPECT_EQ(error_of([&] { rig.browser.go_back(); }), EACCES);
        EXPECT_EQ(error_of([&] { rig.browser.go(closed); }), EACCES);
        EXPECT_EQ(rig.browser.here().path, inner);
        EXPECT_EQ(selected_in(rig.browser), "b");
        EXPECT_EQ(rig.browser.mark_count(), 1U);

        rig.browser.go(rig.sandbox.path(), "closed");
        EXPECT_EQ(error_of([&] { rig.browser.enter_selected(); }), EACCES);
        EXPECT_EQ(rig.browser.here().path, rig.sandbox.path());
        // The directory before is still the same one, in spite of the attempts.
        chmod(closed.c_str(), 0755);
        rig.browser.go_back();
        EXPECT_EQ(rig.browser.here().path, inner);
        EXPECT_EQ(selected_in(rig.browser), "b");
    }
}

TEST(Refresh, FindsWhyALinkCannotBeFollowed) {
    Rig rig;
    rig.sandbox.link("link", "other");
    rig.browser.go(rig.sandbox.place());
    EXPECT_EQ(rig.browser.entry(0).target_error, ENOENT);
    rig.sandbox.link("other", "link");
    age(rig.sandbox.path());
    EXPECT_TRUE(rig.browser.refresh(rig.notice));
    EXPECT_EQ(rig.browser.entry(0).target_error, ELOOP);
}

TEST(Refresh, FindsChangesOfEveryKind) {
    Rig rig;
    rig.sandbox.file("a", "1");
    rig.sandbox.link("link", "a");
    rig.browser.go(rig.sandbox.place());
    EXPECT_FALSE(rig.browser.refresh(rig.notice));
    rig.sandbox.file("a", "12345");
    EXPECT_TRUE(rig.browser.refresh(rig.notice));
    EXPECT_EQ(rig.browser.entry(0).size, 5U);
    chmod(rig.sandbox.path("a").c_str(), 0755);
    EXPECT_TRUE(rig.browser.refresh(rig.notice));
    EXPECT_TRUE(rig.browser.entry(0).is_executable());
    rig.sandbox.remove("a");
    EXPECT_TRUE(rig.browser.refresh(rig.notice));
    EXPECT_TRUE(rig.browser.entry(0).is_broken_link());
    rig.sandbox.directory("/extra");
    EXPECT_TRUE(rig.browser.refresh(rig.notice)) << "the list of the parent directory has changed";
    EXPECT_EQ(rig.browser.parent_entries().size(), 4U);
    rig.sandbox.remove("/extra");
    EXPECT_EQ(rig.notice, "");
}

TEST(Refresh, TheDirectoryDisappears) {
    Rig rig;
    rig.sandbox.directory("a");
    rig.sandbox.directory("a/b");
    rig.sandbox.directory("a/b/c");
    rig.browser.go(rig.sandbox.place("a/b/c"));
    rig.sandbox.remove("a/b");
    rig.refresh();
    EXPECT_EQ(rig.browser.here().path, rig.sandbox.path("a")) << "the next one above that exists";
    EXPECT_NE(rig.notice.find("a/b/c\" does not exist any more"), std::string::npos) << rig.notice;
    // Another directory with the same name is shown without a word.
    rig.sandbox.file("a/old");
    rig.refresh();
    rename(rig.sandbox.path("a").c_str(), rig.sandbox.path("moved").c_str());
    rig.sandbox.directory("a");
    rig.sandbox.file("a/new");
    rig.refresh();
    EXPECT_EQ(names_in(rig.browser), Names{"new"});
    EXPECT_EQ(rig.notice, "");
    // A file in its place.
    rig.sandbox.remove("a");
    rig.sandbox.file("a");
    rig.refresh();
    EXPECT_EQ(rig.browser.here().path, rig.sandbox.path());
    EXPECT_NE(rig.notice, "");
}

TEST(Refresh, WithoutPermissionToListOrToEnter) {
    const test::Unprivileged user;
    if (!user.problem.empty()) GTEST_SKIP() << user.problem;
    Rig rig;
    rig.sandbox.directory("closed", 0111);
    rig.sandbox.directory("names-only", 0444);
    rig.sandbox.file("a");
    const std::string locked = rig.sandbox.path("names-only");
    chmod(locked.c_str(), 0755);
    rig.sandbox.file("names-only/inside");
    chmod(locked.c_str(), 0444);
    rig.browser.go(rig.sandbox.place(), "closed");
    rig.browser.enter_selected();
    EXPECT_EQ(rig.browser.here().path, rig.sandbox.path("closed"));
    EXPECT_EQ(rig.browser.error(), EACCES);
    EXPECT_EQ(rig.browser.count(), 0U);
    rig.refresh();
    EXPECT_EQ(rig.browser.here().path, rig.sandbox.path("closed"));
    chmod(rig.sandbox.path("closed").c_str(), 0755);
    rig.refresh();
    EXPECT_EQ(rig.browser.error(), 0);
    rig.browser.leave();
    rig.browser.select("names-only");
    // Listing is allowed, examining the entries is not. Who is inside already stays there and sees the names.
    EXPECT_EQ(error_of([&] { rig.browser.enter_selected(); }), EACCES);
    EXPECT_EQ(rig.browser.here().path, rig.sandbox.path());
    chmod(locked.c_str(), 0755);
    rig.browser.enter_selected();
    chmod(locked.c_str(), 0444);
    rig.refresh();
    EXPECT_EQ(rig.browser.here().path, locked);
    ASSERT_EQ(rig.browser.count(), 1U);
    EXPECT_EQ(rig.browser.entry(0).name, "inside");
    EXPECT_EQ(rig.browser.entry(0).kind, files::Kind::unknown);
    EXPECT_EQ(rig.browser.entry(0).error, EACCES);
}

TEST(Refresh, DoesNotLeadToADirectoryThatMayNotBeEntered) {
    const test::Unprivileged user;
    if (!user.problem.empty()) GTEST_SKIP() << user.problem;
    for (const mode_t mode : {0, 0400, 0600}) {
        Rig rig;
        rig.sandbox.directory("a");
        rig.sandbox.directory("a/b");
        rig.sandbox.directory("a/b/c");
        const std::string lost = rig.sandbox.path("a/b/c");
        rig.browser.go(rig.sandbox.place("a/b/c"));
        rig.sandbox.remove("a/b/c");
        chmod(rig.sandbox.path("a/b").c_str(), mode);
        rig.refresh();
        // Nobody can say now whether it still exists, so this is no reason to leave.
        EXPECT_EQ(rig.browser.here().path, lost) << std::oct << mode;
        chmod(rig.sandbox.path("a/b").c_str(), 0755);
        rig.sandbox.directory("a/b/c", mode);
        rig.refresh();
        EXPECT_EQ(rig.browser.here().path, rig.sandbox.path("a/b")) << std::oct << mode;
        EXPECT_EQ(rig.notice, "\"" + lost + "\" was replaced: Permission denied");
    }
}

// Large directories are read again only if something has been added or removed. What is visible is always up to date.
TEST(Refresh, OfALargeDirectory) {
    Rig rig;
    for (int index = 10000; index < 12000; ++index) rig.sandbox.file(std::to_string(index), "");
    age(rig.sandbox.path());
    rig.browser.go(rig.sandbox.place(), "11000");
    rig.browser.fit(20);
    const int before = rig.os.calls;
    EXPECT_FALSE(rig.browser.refresh(rig.notice));
    EXPECT_LT(rig.os.calls - before, 100) << "nothing has changed, so not everything is read again";
    test::write_file(rig.sandbox.path("11001"), "now with content");
    EXPECT_TRUE(rig.browser.refresh(rig.notice));
    EXPECT_EQ(rig.browser.entry(1001).size, 16U);
    test::write_file(rig.sandbox.path("10000"), "far away from the window");
    EXPECT_FALSE(rig.browser.refresh(rig.notice));
    EXPECT_TRUE(rig.browser.refresh(rig.notice, true));
    EXPECT_EQ(rig.browser.entry(0).size, 24U);
    EXPECT_EQ(selected_in(rig.browser), "11000");
    rig.sandbox.file("00000");
    EXPECT_TRUE(rig.browser.refresh(rig.notice));
    EXPECT_EQ(rig.browser.count(), 2001U);
    EXPECT_EQ(selected_in(rig.browser), "11000");
}

// Two changes within one step of the clock leave the same time behind.
TEST(Refresh, OfALargeDirectoryWithCoarseTimes) {
    Rig rig;
    rig.os.coarse_times = true;
    for (int index = 10000; index < 11100; ++index) rig.sandbox.file(std::to_string(index), "");
    rig.browser.go(rig.sandbox.place(), "10500");
    rig.browser.fit(20);
    rig.sandbox.file("99999", "");
    EXPECT_TRUE(rig.browser.refresh(rig.notice));
    EXPECT_EQ(rig.browser.count(), 1101U);
}

TEST(Refresh, AHundredThousandEntries) {
    Rig rig;
    const files::Place place = rig.sandbox.place();
    for (int index = 0; index < 100000; ++index) {
        ASSERT_EQ(close(openat(place.handle->get(), ("file" + std::to_string(index)).c_str(), O_CREAT | O_WRONLY, 0600)), 0);
    }
    age(rig.sandbox.path());
    files::Os os;
    Browser browser(os, {}, true);
    const auto milliseconds_for = [](const auto& work) {
        const auto begin = std::chrono::steady_clock::now();
        work();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    };
    // The limits are several times what an ordinary computer needs, because tests share it with other work.
    const double opening = milliseconds_for([&] { browser.go(place); });
    const double moving = milliseconds_for([&] {
        for (int step = 0; step < 1000; ++step) {
            browser.move(step % 2 == 0 ? 90000 : -89999);
            browser.fit(50);
        }
    });
    const double refreshing = milliseconds_for([&] { browser.refresh(rig.notice); });
    RecordProperty("opening_ms", std::to_string(opening));
    RecordProperty("refreshing_ms", std::to_string(refreshing));
    EXPECT_EQ(browser.count(), 100000U);
    EXPECT_EQ(browser.entry(99999).name, "file99999");
    EXPECT_LT(opening, 15000);
    EXPECT_LT(moving, 1000);
    EXPECT_LT(refreshing, 2000);
}

}  // namespace
