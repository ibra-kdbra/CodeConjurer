// Situations that depend on the moment, many times. The other half of their value is under the thread sanitizer.
#include "support.h"

using namespace background;
using namespace testing_support;

namespace {

constexpr int rounds = 200;

// Dispatches as an application does, once per frame, until all tasks have finished and all callbacks have run.
void frames(Pool& pool) {
    while (!pool.waitForAllFor(0s)) {
        pool.dispatch(3);
        std::this_thread::yield();
    }
    while (pool.dispatch() > 0) {}
}

TEST(Stress, CancelWithoutWaitingThenFrames) {
    Pool pool(3);
    for (int round = 0; round < rounds; ++round) {
        int cancelled = 0, succeeded = 0;
        for (int i = 0; i < 5; ++i)
            pool.submit([](Token token) { return token.stopRequested(); })
                .onSuccess([&](bool) { ++succeeded; })
                .onCancel([&] { ++cancelled; });
        pool.cancelAll();
        frames(pool);
        ASSERT_EQ(cancelled + succeeded, 5);
    }
}

TEST(Stress, CancelWithoutWaitingThenDestruction) {
    for (int round = 0; round < rounds; ++round) {
        Pool pool(2);
        for (int i = 0; i < 4; ++i) pool.submit([](Token token) { token.sleepFor(patience); });
        if (round % 2) std::this_thread::yield();
        for (int i = 1; i <= 4; ++i)
            if (const AnyHandle task = pool.find(i)) task.cancel();
    }
}

TEST(Stress, EmptyTasksWaitAndDestruction) {
    for (int round = 0; round < rounds; ++round) {
        Pool pool(4);
        std::vector<Handle<void>> tasks;
        for (int i = 0; i < 20; ++i) tasks.push_back(pool.submit([] {}));
        pool.waitForAll();
        for (const auto& task : tasks) ASSERT_EQ(task.state(), State::succeeded);
    }
}

TEST(Stress, TasksSubmitTasks) {
    for (int round = 0; round < rounds; ++round) {
        std::atomic<int> count{0};
        Gate last;
        Pool pool(3);
        std::function<void(int)> grow = [&](int depth) {
            if (++count == 31) last.open();
            if (depth > 0)
                for (int i = 0; i < 2; ++i) pool.submit([&grow, depth] { grow(depth - 1); });
        };
        pool.submit([&] { grow(4); });
        last.wait();
        pool.waitForAll();
        ASSERT_EQ(count, 31);
    }
}

TEST(Stress, CancellingDoesNotWaitForAStubbornTask) {
    Pool pool(1);
    for (int round = 0; round < rounds; ++round) {
        Gate started, gate;
        const auto stubborn = pool.submit([&] {
            started.open();
            gate.wait();
        });
        started.wait();
        // The gate is still closed: these calls would never return if they waited for the task.
        ASSERT_TRUE(stubborn.cancel());
        ASSERT_EQ(pool.cancelAll(), 1u);
        ASSERT_FALSE(stubborn.isFinished());
        gate.open();
        stubborn.wait();
    }
}

TEST(Stress, NothingRunsAfterTheDestructor) {
    for (int round = 0; round < rounds; ++round) {
        std::atomic<int> running{0};
        {
            Pool pool(2);
            for (int i = 0; i < 4; ++i)
                pool.submit([&](Token token) {
                    ++running;
                    token.sleepFor(patience);
                    std::this_thread::yield();
                    --running;
                });
            if (round % 2) std::this_thread::sleep_for(100us);
        }
        ASSERT_EQ(running, 0);
    }
}

TEST(Stress, SeveralThreadsUseThePool) {
    Pool pool(3);
    constexpr int threads = 4, perThread = 500;
    std::atomic<int> ran{0}, finals{0}, callbacks{0};
    std::vector<std::thread> users;
    for (int user = 0; user < threads; ++user)
        users.emplace_back([&, user] {
            for (int i = 0; i < perThread; ++i) {
                const auto task = pool.submit([&, i](Token token) {
                    ++ran;
                    if (i % 7 == 0) throw std::runtime_error("bad");
                    if (i % 5 == 0) token.sleepFor(10us);
                    return i;
                });
                if (i % 11 != 0) task.onFailure([&](std::exception_ptr) { ++callbacks; }).onCancel([&] { ++callbacks; });
                if (i % 3 == 0) task.onSuccess([&](int) { ++callbacks; });
                const auto copy = task;
                if (i % 4 == user) copy.cancel();
                if (i % 100 == 99) pool.cancelAll();
                if (i % 13 == 0) pool.waitForAll();
                task.wait();
                if (isFinal(copy.state())) ++finals;
                if (i % 3 != 0) try {
                        if (task.get() == i) ++callbacks;
                    } catch (const std::exception&) {
                    }
            }
        });
    std::atomic<bool> allEnded{false};
    std::thread watcher([&] {
        for (std::thread& user : users) user.join();
        allEnded = true;
    });
    std::size_t dispatched = 0;
    pool.setErrorHandler([](const std::string&, std::exception_ptr) {});
    while (!allEnded) {
        dispatched += pool.dispatch(5);
        std::this_thread::yield();
    }
    watcher.join();
    while (const std::size_t count = pool.dispatch()) dispatched += count;
    EXPECT_EQ(finals, threads * perThread);
    EXPECT_LE(ran, threads * perThread);
    EXPECT_GT(ran, 0);
    EXPECT_GT(dispatched, 0u);
    EXPECT_FALSE(pool.find(1));
    EXPECT_EQ(pool.cancelAll(), 0u);
}

TEST(Stress, CancelMeetsTheEnd) {
    // Whoever is first: a request that was in time and a success exclude each other.
    Pool pool(2);
    int inTime = 0;
    for (int round = 0; round < 5000; ++round) {
        const auto task = pool.submit([] { return 1; });
        const bool wasInTime = task.cancel();
        task.wait();
        ASSERT_EQ(task.state(), wasInTime ? State::cancelled : State::succeeded);
        inTime += wasInTime ? 1 : 0;
    }
    RecordProperty("inTime", inTime);
}

}  // namespace
