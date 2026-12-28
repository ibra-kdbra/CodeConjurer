// What takes long happens in the background: the keys go on working, and it can be cancelled.
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include "support/app_rig.hpp"

namespace {

using std::chrono::milliseconds;
using std::chrono::steady_clock;
using test::AppRig;

// Holds threads back until the test opens it.
class Gate {
public:
    void pass() {
        std::unique_lock<std::mutex> lock(mutex_);
        ++waiting_;
        most_ = std::max(most_, waiting_);
        changed_.notify_all();
        changed_.wait(lock, [&] { return open_; });
        --waiting_;
        changed_.notify_all();
    }
    void open() {
        const std::lock_guard<std::mutex> lock(mutex_);
        open_ = true;
        changed_.notify_all();
    }
    bool wait_for(int count) {
        std::unique_lock<std::mutex> lock(mutex_);
        return changed_.wait_for(lock, std::chrono::seconds(20), [&] { return waiting_ == count; });
    }
    int most() {
        const std::lock_guard<std::mutex> lock(mutex_);
        return most_;
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    int waiting_ = 0;
    int most_ = 0;
    bool open_ = false;
};

struct Work : AppRig, testing::Test {
    Work() { threads = true; }
    // Threads may still use the gate and the files when a test ends early.
    ~Work() override {
        gate.open();
        gate.wait_for(0);
        if (app) app->stop_working(steady_clock::now() + std::chrono::seconds(20));
        app.reset();
    }
    // Like keys(), but without waiting for the end of an action.
    void press(const std::string& bytes) {
        term::KeyDecoder decoder;
        decoder.feed(bytes);
        decoder.give_up();
        while (const auto key = decoder.next()) app->press(*key);
        settle(milliseconds(5));
    }
    // An action that waits in the middle: the source is opened, but not read.
    void start_copying(const std::string& name) {
        os->before_open = [this, name](const std::string& opened) {
            if (opened == name && copying) gate.pass();
        };
        start({}, name);
        hold_back_from_now_on();
        press(":cp target\r");
        ASSERT_TRUE(gate.wait_for(1));
    }
    // From now on an action that opens the entry is held back. The preview opens it as well, so it has to be finished
    // before; otherwise two threads would wait at the gate, or the wrong one.
    void hold_back_from_now_on() {
        settle();
        ASSERT_NE(app->state().preview.kind, files::Preview::Kind::loading);
        copying = true;
    }
    std::atomic<bool> copying{false};
    Gate gate;
};

TEST_F(Work, GoesOnWhileTheKeysAreUsed) {
    sandbox.file("a", "text");
    sandbox.file("b");
    sandbox.directory("target");
    start_copying("a");
    EXPECT_TRUE(app->is_working());
    EXPECT_EQ(last_line().find("cp \"a\" to \"target\": "), 0U) << last_line();
    EXPECT_NE(last_line().find("Esc cancels"), std::string::npos);
    press("j");
    EXPECT_EQ(selected(), "b");
    press(":");
    EXPECT_EQ(message(), "wait until cp \"a\" to \"target\" has ended, or cancel it with Esc");
    press("u");
    EXPECT_EQ(message(), "wait until cp \"a\" to \"target\" has ended, or cancel it with Esc");
    gate.open();
    settle();
    EXPECT_FALSE(app->is_working());
    EXPECT_EQ(message(), "cp \"a\" to \"target\": done");
    EXPECT_EQ(sandbox.read("target/a"), "text");
}

TEST_F(Work, IsCancelledByEscape) {
    sandbox.file("a", "text");
    sandbox.directory("target");
    start_copying("a");
    press("\x1b");
    EXPECT_NE(last_line().find("cancelling"), std::string::npos) << last_line();
    gate.open();
    settle();
    EXPECT_EQ(message(), "cp \"a\" to \"target\": cancelled");
    EXPECT_TRUE(sandbox.names("target").empty());
    EXPECT_EQ(sandbox.read("a"), "text");
}

TEST_F(Work, IsNotLeftByAccident) {
    sandbox.file("a", "text");
    sandbox.directory("target");
    start_copying("a");
    press("q");
    EXPECT_EQ(last_line().find("cp \"a\" to \"target\" is still running. Cancel it and quit?"), 0U) << last_line();
    press("\r");
    EXPECT_FALSE(app->ended());
    press("qy");
    EXPECT_TRUE(app->ended());
    EXPECT_FALSE(app->stop_working(steady_clock::now() + milliseconds(20))) << "it still hangs";
    gate.open();
    EXPECT_TRUE(app->stop_working(steady_clock::now() + std::chrono::seconds(20)));
    EXPECT_TRUE(sandbox.names("target").empty());
}

TEST_F(Work, AQuestionThatAppearsSuddenlyIsNotAnsweredByAccident) {
    sandbox.file("a", "new");
    sandbox.directory("target");
    start_copying("a");
    sandbox.file("target/a", "old");
    press("j");
    gate.open();
    settle();
    EXPECT_EQ(last_line().find("\"a\" exists."), 0U) << last_line();
    press("r");  // the key for reading again, pressed at that moment
    EXPECT_EQ(last_line().find("\"a\" exists."), 0U);
    EXPECT_EQ(sandbox.read("target/a"), "old");
    std::this_thread::sleep_for(milliseconds(550));
    press("r");
    settle();
    EXPECT_EQ(sandbox.read("target/a"), "new");
    EXPECT_EQ(trashed(), std::vector<std::string>{"a"});
}

TEST_F(Work, SeveralEntriesCancelledInTheMiddle) {
    sandbox.file("a", "1");
    sandbox.file("b", "2");
    sandbox.file("c", "3");
    sandbox.directory("target");
    os->before_open = [this](const std::string& opened) {
        if (opened == "b" && copying) gate.pass();
    };
    start();
    press(" j j ");
    ASSERT_EQ(browser().targets(), (std::vector<std::string>{"a", "b", "c"}));
    hold_back_from_now_on();
    press(":cp target\r");
    ASSERT_TRUE(gate.wait_for(1));
    press("\x1b");
    gate.open();
    settle();
    EXPECT_EQ(message(), "cp 3 entries to \"target\": cancelled, 1 of 3 done");
    EXPECT_EQ(sandbox.names("target"), std::vector<std::string>{"a"});
    EXPECT_EQ(browser().targets(), (std::vector<std::string>{"b", "c"})) << "what is not done stays marked";
    press("u");
    settle();
    EXPECT_TRUE(sandbox.names("target").empty()) << "what was done can be taken back";
}

TEST_F(Work, AfterCancellingThereAreNoMoreQuestions) {
    sandbox.file("a", "1");
    sandbox.file("b", "2");
    sandbox.directory("target");
    sandbox.file("target/a", "old");
    os->before_open = [this](const std::string& opened) {
        if (opened == "b" && copying) gate.pass();
    };
    start();
    press(" j ");
    hold_back_from_now_on();
    press(":cp target\r");
    ASSERT_TRUE(gate.wait_for(1));
    press("\x1b");
    gate.open();
    settle();
    EXPECT_FALSE(app->state().question.has_value());
    EXPECT_EQ(message(), "cp 2 entries to \"target\": cancelled, 0 of 2 done");
    EXPECT_EQ(sandbox.names("target"), std::vector<std::string>{"a"});
    EXPECT_EQ(sandbox.read("target/a"), "old");
}

// While the entries are counted the list can be used, also to press q. The y that is meant for "quit?" must not confirm
// that something is deleted for good.
TEST_F(Work, TheQuestionBeforeDeletingWaitsForItsTurn) {
    sandbox.directory("photos");
    sandbox.file("photos/1");
    os->before_open = [this](const std::string& opened) {
        if (opened == "photos" && copying) gate.pass();
    };
    start();
    hold_back_from_now_on();
    press(":delete\r");
    ASSERT_TRUE(gate.wait_for(1));
    press("q");
    ASSERT_NE(last_line().find("Cancel it and quit?"), std::string::npos) << last_line();
    gate.open();
    settle();
    std::this_thread::sleep_for(milliseconds(550));
    EXPECT_NE(last_line().find("Cancel it and quit?"), std::string::npos) << last_line();
    press("n");
    EXPECT_EQ(last_line().find("Delete \"photos\" with 1 entry inside for good?"), 0U) << last_line();
    press("y");  // too quick to be an answer to what has just appeared
    settle();
    EXPECT_TRUE(sandbox.exists("photos/1"));
    std::this_thread::sleep_for(milliseconds(550));
    press("y");
    settle();
    EXPECT_FALSE(sandbox.exists("photos"));
}

TEST_F(Work, TheQuestionBeforeDeletingDoesNotInterruptASearch) {
    sandbox.directory("photos");
    sandbox.file("photos/1");
    sandbox.file("yes");
    os->before_open = [this](const std::string& opened) {
        if (opened == "photos" && copying) gate.pass();
    };
    start();
    hold_back_from_now_on();
    press(":delete\r");
    ASSERT_TRUE(gate.wait_for(1));
    press("/");
    gate.open();
    settle();
    std::this_thread::sleep_for(milliseconds(550));
    press("yes");
    EXPECT_EQ(selected(), "yes") << last_line();
    EXPECT_TRUE(sandbox.exists("photos/1"));
}

// The answer to one question is not the answer to the next one, for which nobody has seen the text yet.
TEST_F(Work, AQuestionThatWasWaitingIsNotAnsweredByTheNextKey) {
    sandbox.file("a", "new");
    sandbox.directory("target");
    start_copying("a");
    sandbox.file("target/a", "old");
    press("/");
    gate.open();
    settle();
    press("tar\r" "r");  // finds something and wants to read the directory again
    EXPECT_NE(last_line().find("\"a\" exists."), std::string::npos) << last_line();
    EXPECT_EQ(sandbox.read("target/a"), "old");
}

// Marks belong to a directory. What ends in the background must not change those made somewhere else in the meantime.
TEST_F(Work, MarksInAnotherDirectoryStay) {
    sandbox.file("a", "text");
    sandbox.directory("target");
    sandbox.directory("other");
    sandbox.file("other/a");
    start_copying("a");
    press("gjl ");
    ASSERT_EQ(browser().here().path, sandbox.path("other"));
    ASSERT_EQ(browser().mark_count(), 1U);
    gate.open();
    settle();
    EXPECT_EQ(sandbox.read("target/a"), "text");
    EXPECT_EQ(browser().mark_count(), 1U);
}

// A file on a network that does not answer.
TEST_F(Work, APreviewThatHangsDisturbsNobody) {
    for (int index = 10; index < 22; ++index) sandbox.file("slow" + std::to_string(index), "at last\n");
    sandbox.file("a", "quick\n");
    os->before_open = [&](const std::string& opened) {
        if (opened.rfind("slow", 0) == 0) gate.pass();
    };
    start();
    EXPECT_TRUE(shows("quick"));
    const auto begin = steady_clock::now();
    for (int step = 0; step < 12; ++step) {
        app->press({term::Key::Name::down, {}, 0});
        settle(milliseconds(15));
        EXPECT_TRUE(shows("(loading)")) << all();
        if (step < 9) {
            std::this_thread::sleep_for(milliseconds(310));  // longer than a preview is waited for
            settle(milliseconds(1));
        }
    }
    EXPECT_LT(steady_clock::now() - begin, std::chrono::seconds(15));
    EXPECT_LE(gate.most(), 8) << "not a new thread for every key";
    EXPECT_GE(gate.most(), 2);
    gate.open();
    ASSERT_TRUE(gate.wait_for(0));
    for (int attempt = 0; attempt < 100 && !shows("at last"); ++attempt) settle(milliseconds(50));
    EXPECT_TRUE(shows("at last"));
    press("g");
    settle();
    EXPECT_TRUE(shows("quick"));
}

TEST_F(Work, WalkingQuicklyThroughManyFiles) {
    for (int index = 100; index < 400; ++index) sandbox.file(std::to_string(index), "content of " + std::to_string(index));
    start();
    const auto begin = steady_clock::now();
    for (int step = 0; step < 299; ++step) {
        app->press({term::Key::Name::down, {}, 0});
        settle(milliseconds(15));
        draw();
    }
    EXPECT_LT(steady_clock::now() - begin, std::chrono::seconds(15)) << "50 ms for each key";
    settle();
    EXPECT_TRUE(shows("content of 399"));
}

}  // namespace
