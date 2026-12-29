// The layer for openFrameworks, together with the stand-in. The addon has one pool for the whole program; so every test
// that needs a fresh one runs in a process of its own.
#include "ofxAsync.h"
#include "support.h"

#include <set>

using namespace testing_support;

namespace {

// Runs a function in a new process, which has to end by itself and without a failure.
void inNewProcess(void (*function)()) {
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    EXPECT_EXIT(
        {
            function();
            std::fflush(nullptr);
            std::exit(::testing::Test::HasFailure() ? 1 : 0);
        },
        ::testing::ExitedWithCode(0), "");
}

int twice(int n) { return 2 * n; }

TEST(AddonDeathTest, NumbersCountFromOne) {
    inNewProcess([] {
        EXPECT_FALSE(ofxAsync::isRunning(1));
        ofxAsync::stop(1);
        ofxAsync::waitFor(1);
        ofxAsync::stopAll();
        ofxAsync::waitForAll();
        ofxAsync::update();
        EXPECT_EQ(ofEvents().update.size(), 0u) << "queries do not start anything";
        for (int expected = 1; expected <= 5; ++expected) {
            int id = ofxAsync::run([] {});
            EXPECT_EQ(id, expected);
        }
        ofxAsync::waitForAll();
        EXPECT_EQ(ofxAsync::run([] {}), 6) << "never used again";
        EXPECT_EQ(ofEvents().update.size(), 1u);
        EXPECT_EQ(ofEvents().exit.size(), 1u);
    });
}

TEST(AddonDeathTest, NumberOfWorkers) {
    inNewProcess([] {
        EXPECT_EQ(messageOfThrown<std::invalid_argument>([] { ofxAsync::setWorkers(0); }),
                  "ofxAsync::setWorkers() needs at least one worker, not 0");
        ofxAsync::setWorkers(5);
        ofxAsync::setWorkers(2);
        std::atomic<int> running{0};
        std::atomic<int> highest{0};
        Gate both;
        for (int i = 0; i < 50; ++i)
            ofxAsync::run([&] {
                const int now = ++running;
                if (now > highest) highest = now;
                if (now == 2) both.open();
                both.wait();
                --running;
            });
        ofxAsync::waitForAll();
        EXPECT_EQ(highest, 2);
        EXPECT_EQ(messageOfThrown<std::logic_error>([] { ofxAsync::setWorkers(3); }),
                  "ofxAsync::setWorkers() was called after the first task");
    });
}

TEST(Addon, RunTakesFunctionsWithAndWithoutToken) {
    std::atomic<int> sum{0};
    int first = ofxAsync::run([&] { sum += 1; });
    int second = ofxAsync::run([&](ofxAsync::Token token) { sum += token.stopRequested() ? 0 : 10; });
    int third = ofxAsync::run(std::bind(twice, 4), "with a value nobody wants");
    EXPECT_GT(first, 0);
    EXPECT_EQ(second, first + 1);
    EXPECT_EQ(third, first + 2);
    ofxAsync::waitFor(first);
    ofxAsync::waitFor(second);
    ofxAsync::waitFor(third);
    EXPECT_EQ(sum, 11);
}

TEST(Addon, IsRunningWhileWaitingOrRunning) {
    Gate gate;
    std::vector<int> ids;
    for (int i = 0; i < 100; ++i) ids.push_back(ofxAsync::run([&] { gate.wait(); }));
    for (const int id : ids) {
        EXPECT_TRUE(ofxAsync::isRunning(id));
        EXPECT_TRUE(ofxAsync::exists(id));
    }
    gate.open();
    ofxAsync::waitForAll();
    for (const int id : ids) {
        EXPECT_FALSE(ofxAsync::isRunning(id));
        EXPECT_FALSE(ofxAsync::exists(id));
    }
}

TEST(Addon, UnknownNumbersAreIgnored) {
    ofxAsync::run([] {});
    for (const int id : {0, -1, 1000000, std::numeric_limits<int>::max(), std::numeric_limits<int>::min()}) {
        EXPECT_FALSE(ofxAsync::isRunning(id));
        EXPECT_FALSE(ofxAsync::exists(id));
        ofxAsync::stop(id);
        ofxAsync::stop(id, false);
        ofxAsync::waitFor(id);
    }
}

TEST(Addon, StopWaitsByDefault) {
    std::atomic<bool> hasReturned{false};
    Gate started;
    const int id = ofxAsync::run([&](ofxAsync::Token token) {
        started.open();
        token.sleepFor(patience);
        std::this_thread::yield();
        hasReturned = true;
    });
    started.wait();
    ofxAsync::stop(id);
    EXPECT_TRUE(hasReturned);
    EXPECT_FALSE(ofxAsync::isRunning(id));
}

TEST(Addon, StopWithoutWaitingTellsTheTruth) {
    for (int round = 0; round < 200; ++round) {
        Gate started, gate;
        const int id = ofxAsync::run([&] {
            started.open();
            gate.wait();
        });
        started.wait();
        if (round % 2) ofxAsync::stop(id, false);
        else ofxAsync::stopAll(false);
        ASSERT_TRUE(ofxAsync::isRunning(id));
        standin::frame();
        ASSERT_TRUE(ofxAsync::isRunning(id));
        gate.open();
        ofxAsync::waitFor(id);
        ASSERT_FALSE(ofxAsync::isRunning(id));
        standin::frame();
    }
}

TEST(Addon, StopAll) {
    std::atomic<int> count{0};
    std::vector<int> ids;
    for (int i = 0; i < 20; ++i) ids.push_back(ofxAsync::run([&](ofxAsync::Token token) {
        ++count;
        token.sleepFor(patience);
        --count;
    }));
    ofxAsync::stopAll();
    EXPECT_EQ(count, 0);
    for (const int id : ids) EXPECT_FALSE(ofxAsync::isRunning(id));
}

TEST(Addon, InsideATask) {
    Gate gate, otherIsSubmitted;
    std::atomic<int> self{0};
    const int other = ofxAsync::run([&] { gate.wait(); });
    std::string log;
    self = ofxAsync::run([&](ofxAsync::Token token) {
        otherIsSubmitted.wait();
        const auto note = [&](auto&& function) {
            log += messageOfThrown<ofxAsync::WaitInsideTask>(function) == "no exception" ? "allowed;" : "refused;";
        };
        note([&] { ofxAsync::stop(other); });
        note([&] { ofxAsync::stopAll(); });
        note([&] { ofxAsync::waitFor(other); });
        note([&] { ofxAsync::waitFor(self); });
        note([&] { ofxAsync::waitForAll(); });
        log += token.stopRequested() ? "stopped;" : "goes on;";
        note([&] { ofxAsync::stop(other, false); });
        note([&] { ofxAsync::run([] {}); });
        note([&] { ofxAsync::stop(self); });
        log += token.stopRequested() ? "stopped;" : "goes on;";
        note([&] { ofxAsync::stopAll(false); });
    });
    otherIsSubmitted.open();
    ofxAsync::waitFor(self);
    gate.open();
    ofxAsync::waitForAll();
    EXPECT_EQ(log, "refused;refused;refused;refused;refused;goes on;allowed;allowed;allowed;stopped;allowed;");
}

TEST(Addon, CallbacksRunInTheUpdateEvent) {
    std::string log;
    ofxAsync::submit([] { return 1; }).onSuccess([&](int value) { log += std::to_string(value) + ";"; });
    ofxAsync::waitForAll();
    EXPECT_EQ(log, "");
    standin::frame();
    EXPECT_EQ(log, "1;");
    // Calling it as well does no harm next to the event.
    ofxAsync::submit([] { return 2; }).onSuccess([&](int value) { log += std::to_string(value) + ";"; });
    ofxAsync::waitForAll();
    ofxAsync::update();
    EXPECT_EQ(log, "1;2;");
    standin::frame();
    ofxAsync::update();
    EXPECT_EQ(log, "1;2;");
}

TEST(Addon, TimePerFrame) {
    int count = 0;
    for (int i = 0; i < 5; ++i) ofxAsync::submit([] {}).onSuccess([&] { ++count; });
    ofxAsync::waitForAll();
    ofxAsync::setTimePerFrame(0us);
    standin::frame();
    EXPECT_EQ(count, 1);
    standin::frame();
    EXPECT_EQ(count, 2);
    ofxAsync::setTimePerFrame(std::chrono::hours(1));
    standin::frame();
    EXPECT_EQ(count, 5);
}

TEST(Addon, ErrorsGoToTheLog) {
    standin::frame();
    const std::size_t before = standin::log().size();
    ofxAsync::run([] { throw std::runtime_error("no such file"); }, "loading");
    ofxAsync::submit([] {}).onSuccess([] { throw std::runtime_error("bad callback"); });
    ofxAsync::submit([] {}).onSuccess([] { throw 5; });
    ofxAsync::submit([] {}).onSuccess([] { ofxAsync::update(); });
    ofxAsync::waitForAll();
    for (int i = 0; i < 5; ++i) standin::frame();
    std::vector<std::string> log = standin::log();
    log.erase(log.begin(), log.begin() + static_cast<std::ptrdiff_t>(before));
    EXPECT_EQ(log.size(), 4u);
    const std::set<std::string> expected{"error ofxAsync: task 'loading' failed: no such file",
                                         "error ofxAsync: a callback failed: bad callback",
                                         "error ofxAsync: a callback failed: an exception of an unknown type",
                                         "error ofxAsync: update(): a callback cannot call dispatch()"};
    EXPECT_EQ(std::set<std::string>(log.begin(), log.end()), expected);
}

TEST(Addon, HandlesHaveEverything) {
    const ofxAsync::Handle<int> handle = ofxAsync::submit([] { return 5; }, "five");
    EXPECT_EQ(handle.name(), "five");
    EXPECT_EQ(handle.get(), 5);
    EXPECT_EQ(handle.state(), ofxAsync::State::succeeded);
    EXPECT_FALSE(ofxAsync::isRunning(static_cast<int>(handle.number())));
}

TEST(AddonDeathTest, ExitEventEndsEverything) {
    inNewProcess([] {
        const auto record = std::make_shared<Tracked::Record>();
        std::atomic<bool> hasReturned{false};
        Gate started;
        const int id = ofxAsync::run([&](ofxAsync::Token token) {
            started.open();
            token.sleepFor(patience);
            hasReturned = true;
        });
        const auto finished = ofxAsync::submit([] {});
        finished.onSuccess([tracked = Tracked(record)] { ADD_FAILURE() << "ran after the exit"; });
        started.wait();
        standin::exit();
        EXPECT_TRUE(hasReturned);
        EXPECT_FALSE(ofxAsync::isRunning(id));
        EXPECT_EQ(record->living, 0) << "callbacks are destroyed while the window still exists";
        EXPECT_EQ(standin::log(), std::vector<std::string>()) << "nothing to complain about";
        EXPECT_THROW(ofxAsync::run([] {}), ofxAsync::PoolClosed);
        EXPECT_THROW(finished.onFailure([](std::exception_ptr) {}), ofxAsync::PoolClosed);
        // What else can come in the last moments.
        standin::frame();
        standin::exit();
        ofxAsync::update();
        ofxAsync::stop(id);
        ofxAsync::stopAll();
        ofxAsync::waitForAll();
    });
}

TEST(AddonDeathTest, ExitNamesStubbornTasks) {
    inNewProcess([] {
        ofxAsync::setWorkers(2);
        Gate gate;
        Gate started;
        ofxAsync::run([&] {
            started.open();
            gate.wait();
        }, "stubborn");
        ofxAsync::run([](ofxAsync::Token token) { token.sleepFor(patience); }, "obedient");
        started.wait();
        // Opens the gate as soon as the message is there: this test needs the one second, but does not depend on more.
        std::thread watcher([&] {
            while (standin::log().empty()) std::this_thread::sleep_for(1ms);
            gate.open();
        });
        standin::exit();
        watcher.join();
        EXPECT_EQ(standin::log(), std::vector<std::string>{"warning ofxAsync: task 'stubborn' was asked to stop, but is "
                                                           "still running; the application waits for it"});
    });
}

}  // namespace
