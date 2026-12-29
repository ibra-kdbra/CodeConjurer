// Workers, limits, shutdown, and the time after it.
#include "support.h"

#include <csignal>
#include <dirent.h>
#include <pthread.h>
#include <set>

using namespace background;
using namespace testing_support;

namespace {

// The threads of this process according to the system, where it can tell.
std::set<std::string> threads() {
    std::set<std::string> numbers;
    if (DIR* const directory = opendir("/proc/self/task")) {
        while (const dirent* entry = readdir(directory))
            if (entry->d_name[0] != '.') numbers.insert(entry->d_name);
        closedir(directory);
    }
    return numbers;
}

// The highest number of tasks that run at the same time.
struct Counter {
    std::atomic<int> running{0};
    std::atomic<int> highest{0};
    void enter() {
        const int now = ++running;
        int before = highest;
        while (now > before && !highest.compare_exchange_weak(before, now)) {}
    }
    void leave() { --running; }
};

TEST(Workers, RunAsManyTasksAsThereAreWorkers) {
    for (const int workers : {1, 2, 4}) {
        SCOPED_TRACE(workers);
        Pool pool(workers);
        EXPECT_EQ(pool.workers(), workers);
        Counter counter;
        Gate all;
        for (int i = 0; i < 200; ++i)
            pool.submit([&] {
                counter.enter();
                // The first tasks wait for each other. So the number is certainly reached, and nobody leaves before.
                if (counter.running == workers) all.open();
                all.wait();
                std::this_thread::yield();
                counter.leave();
            });
        pool.waitForAll();
        EXPECT_EQ(counter.highest, workers);
    }
}

TEST(Workers, DefaultLeavesOneProcessorFree) {
    const int processors = static_cast<int>(std::thread::hardware_concurrency());
    EXPECT_EQ(Pool().workers(), std::max(1, processors - 1));
    EXPECT_EQ(Pool(Settings{}).workers(), std::max(1, processors - 1));
}

TEST(Workers, AreAtLeastOne) {
    EXPECT_EQ(messageOfThrown<std::invalid_argument>([] { Pool pool(0); }), "a pool needs at least one worker, not 0");
    EXPECT_EQ(messageOfThrown<std::invalid_argument>([] { Pool pool(-3); }), "a pool needs at least one worker, not -3");
}

TEST(Workers, AreStartedWhenTheyAreNeeded) {
    // With the first thread, a sanitizer may start one of its own.
    std::set<std::string> before;
    std::thread([&] { before = threads(); }).join();
    if (before.empty()) GTEST_SKIP() << "the threads are unknown";
    const auto countNewThreads = [&before] {
        int count = 0;
        for (const std::string& thread : threads()) count += before.count(thread) == 0 ? 1 : 0;
        return count;
    };
    Pool pool(1000000);
    EXPECT_EQ(countNewThreads(), 0);
    pool.submit([] {}).wait();
    EXPECT_EQ(countNewThreads(), 1);
    Gate gate;
    pool.submit([&] { gate.wait(); });
    pool.submit([&] { gate.wait(); });
    EXPECT_LE(countNewThreads(), 3);
    gate.open();
    pool.shutdown();
    // The system can list a thread for a moment after it was joined.
    const auto end = std::chrono::steady_clock::now() + patience;
    while (countNewThreads() > 0 && std::chrono::steady_clock::now() < end) std::this_thread::yield();
    EXPECT_EQ(countNewThreads(), 0);
}

#ifdef __GLIBC__
// While this exists, the system refuses to create threads, because each would get a stack of 64 TiB.
class NoMoreThreads {
public:
    NoMoreThreads() {
        pthread_attr_t huge;
        pthread_getattr_default_np(&before_);
        pthread_getattr_default_np(&huge);
        pthread_attr_setstacksize(&huge, std::size_t{1} << 46);
        pthread_setattr_default_np(&huge);
        pthread_attr_destroy(&huge);
    }
    ~NoMoreThreads() {
        pthread_setattr_default_np(&before_);
        pthread_attr_destroy(&before_);
    }

private:
    pthread_attr_t before_;
};

TEST(Workers, SystemWithoutThreads) {
    Pool pool(3);
    {
        const NoMoreThreads none;
        EXPECT_THROW(pool.submit([] {}), std::system_error);
    }
    EXPECT_FALSE(pool.find(1));
    pool.waitForAll();
    EXPECT_EQ(pool.submit([] { return 1; }).number(), 1u) << "the refused task has left nothing behind";
    {
        // With one worker everything still gets done.
        const NoMoreThreads none;
        std::vector<Handle<int>> tasks;
        for (int i = 0; i < 100; ++i) tasks.push_back(pool.submit([i] { return i; }));
        for (int i = 0; i < 100; ++i) EXPECT_EQ(tasks[i].get(), i);
    }
}
#endif

TEST(Workers, UnusedPool) {
    Pool pool;
    EXPECT_EQ(pool.dispatch(), 0u);
    EXPECT_EQ(pool.cancelAll(), 0u);
    pool.waitForAll();
    pool.cancelAllAndWait();
    EXPECT_TRUE(pool.runningTasks().empty());
}

TEST(QueueLimit, Throws) {
    Settings settings;
    settings.workers = 1;
    settings.maxWaiting = 2;
    for (int round = 0; round < 200; ++round) {
        Pool pool(settings);
        Gate gate;
        int count = 0;
        // Whether the worker has already taken the first task or not must not matter.
        for (int i = 0; i < 3; ++i)
            pool.submit([&] {
                gate.wait();
                ++count;
            });
        ASSERT_EQ(messageOfThrown<QueueFull>([&] { pool.submit([&] { ++count; }); }),
                  "the limit of 2 waiting tasks is reached");
        ASSERT_THROW(pool.submit([] {}), QueueFull);
        gate.open();
        pool.waitForAll();
        ASSERT_EQ(pool.submit([] { return 1; }).number(), 4u);
        pool.waitForAll();
        ASSERT_EQ(count, 3);
    }
}

TEST(QueueLimit, OfZeroNeedsAFreeWorker) {
    Pool pool(Settings{2, 0});
    for (int round = 0; round < 200; ++round) {
        Gate gate;
        const auto first = pool.submit([&] { gate.wait(); });
        const auto second = pool.submit([&] { gate.wait(); });
        ASSERT_THROW(pool.submit([] {}), QueueFull);
        gate.open();
        // As soon as a task is finished, its worker counts as free.
        first.wait();
        const auto third = pool.submit([] {});
        second.wait();
        third.wait();
    }
}

TEST(QueueLimit, CancelledTasksLeaveTheQueue) {
    Pool pool(Settings{1, 1});
    Gate gate;
    pool.submit([&] { gate.wait(); });
    const auto waiting = pool.submit([] {});
    EXPECT_THROW(pool.submit([] {}), QueueFull);
    waiting.cancel();
    pool.submit([] {});
    EXPECT_THROW(pool.submit([] {}), QueueFull);
    gate.open();
}

TEST(Finding, UnfinishedTasks) {
    Pool pool(1);
    Gate started, gate;
    pool.submit([&] {
        started.open();
        gate.wait();
    }, "first");
    pool.submit([] {}, "second");
    started.wait();
    EXPECT_EQ(pool.find(1).name(), "first");
    EXPECT_EQ(pool.find(2).name(), "second");
    EXPECT_FALSE(pool.find(0));
    EXPECT_FALSE(pool.find(3));
    EXPECT_EQ(pool.runningTasks(), std::vector<std::string>{"task 'first'"});
    gate.open();
    pool.waitForAll();
    EXPECT_FALSE(pool.find(1));
    EXPECT_FALSE(pool.find(2));
}

TEST(ShuttingDown, CancelsByDefault) {
    Pool pool(1);
    Gate started;
    const auto running = pool.submit([&](Token token) {
        started.open();
        token.sleepFor(patience);
    });
    const auto waiting = pool.submit([] { ADD_FAILURE() << "was started"; });
    started.wait();
    pool.shutdown();
    EXPECT_EQ(running.state(), State::cancelled);
    EXPECT_EQ(waiting.state(), State::cancelled);
    EXPECT_EQ(messageOfThrown<PoolClosed>([&] { pool.submit([] {}); }),
              "the pool is shutting down and takes no new tasks");
    pool.shutdown();
    pool.shutdown(Shutdown::finish);
}

TEST(ShuttingDown, RunsWhatWasAcceptedAndRefusesTheRest) {
    Pool pool(1);
    int accepted = 0, count = 0;
    Gate started;
    pool.submit([&] {
        started.open();
        try {
            for (;; ++accepted) {
                pool.submit([&] { ++count; });
                std::this_thread::yield();
            }
        } catch (const PoolClosed&) {
        }
    });
    started.wait();
    pool.shutdown(Shutdown::finish);
    EXPECT_EQ(count, accepted);
}

TEST(ShuttingDown, FinishRunsAllWaitingTasks) {
    Pool pool(2);
    Gate gate;
    std::atomic<int> count{0};
    pool.submit([&] { gate.wait(); });
    for (int i = 0; i < 100; ++i) pool.submit([&] { ++count; });
    gate.open();
    pool.shutdown(Shutdown::finish);
    EXPECT_EQ(count, 100);
}

TEST(ShuttingDown, WithATime) {
    Pool pool(1);
    Gate started, gate;
    const auto stubborn = pool.submit([&] {
        started.open();
        gate.wait();
    }, "stubborn");
    started.wait();
    EXPECT_FALSE(pool.shutdownFor(Shutdown::finish, 1ms));
    EXPECT_FALSE(pool.shutdownFor(Shutdown::cancel, 1ms));
    EXPECT_THROW(pool.submit([] {}), PoolClosed);
    EXPECT_EQ(pool.runningTasks(), std::vector<std::string>{"task 'stubborn'"});
    gate.open();
    EXPECT_TRUE(pool.shutdownFor(Shutdown::cancel, patience));
    EXPECT_EQ(stubborn.state(), State::cancelled);
}

TEST(ShuttingDown, CallbacksStillRunAfterwards) {
    Pool pool(1);
    Gate started;
    std::string log;
    pool.submit([&](Token token) {
        started.open();
        token.sleepFor(patience);
    }).onCancel([&] { log += "running;"; });
    const auto waiting = pool.submit([] {}).onCancel([&] { log += "waiting;"; });
    started.wait();
    pool.shutdown();
    EXPECT_EQ(log, "");
    EXPECT_EQ(pool.dispatch(), 2u);
    EXPECT_TRUE(log == "waiting;running;" || log == "running;waiting;") << log;
    waiting.onFailure([](std::exception_ptr) {});
    EXPECT_EQ(pool.dispatch(), 0u);
}

TEST(ShuttingDown, BySeveralThreads) {
    for (int round = 0; round < 200; ++round) {
        Pool pool(2);
        std::atomic<int> count{0};
        for (int i = 0; i < 10; ++i) pool.submit([&] { ++count; });
        std::thread other([&] {
            pool.shutdown(Shutdown::finish);
            EXPECT_EQ(count, 10);
        });
        pool.shutdown(Shutdown::finish);
        EXPECT_EQ(count, 10);
        other.join();
    }
}

TEST(ShuttingDown, ByACallback) {
    auto pool = std::make_unique<Pool>(1);
    bool secondHasRun = false;
    pool->submit([] {}).onSuccess([&] { pool.reset(); });
    pool->submit([] {}).onSuccess([&] { secondHasRun = true; });
    pool->waitForAll();
    EXPECT_EQ(pool->dispatch(), 1u);
    EXPECT_FALSE(pool);
    EXPECT_FALSE(secondHasRun);
}

TEST(Closing, LikeTheDestructor) {
    Pool pool(1);
    const auto record = std::make_shared<Tracked::Record>();
    const auto task = pool.submit([] {}).onSuccess([tracked = Tracked(record)] { ADD_FAILURE() << "a callback has run"; });
    pool.close();
    EXPECT_EQ(record->living, 0);
    EXPECT_EQ(pool.dispatch(), 0u);
    EXPECT_EQ(messageOfThrown<PoolClosed>([&] { task.onFailure([](std::exception_ptr) {}); }),
              "the pool is gone, the callback would never run");
    pool.setErrorHandler([](const std::string&, std::exception_ptr) {});
    pool.close();
}

TEST(Destroying, WithTasksInAllStates) {
    for (int round = 0; round < 50; ++round) {
        const auto captured = std::make_shared<Tracked::Record>();
        const auto inCallbacks = std::make_shared<Tracked::Record>();
        std::atomic<bool> hasReturned{false};
        Handle<void> waiting, running, failed, finishedLater;
        Handle<int> finished;
        Token kept;
        {
            Pool pool(1);
            Gate started;
            const auto never = [tracked = Tracked(inCallbacks)] { ADD_FAILURE() << "a destructor has run a callback"; };
            finished = pool.submit([tracked = Tracked(captured)] { return 7; });
            failed = pool.submit([tracked = Tracked(captured)] { throw std::runtime_error("bad"); });
            running = pool.submit([&, tracked = Tracked(captured)](Token token) {
                kept = token;
                started.open();
                token.sleepFor(patience);
                std::this_thread::yield();
                hasReturned = true;
            });
            running.onSuccess(never).onCancel(never);
            waiting = pool.submit([tracked = Tracked(captured)] { ADD_FAILURE() << "was started"; });
            waiting.onCancel(never);
            started.wait();
        }
        // The pool is gone. No task is running, nothing is left of them, and the handles still work.
        ASSERT_TRUE(hasReturned);
        ASSERT_EQ(captured->living, 0);
        ASSERT_EQ(inCallbacks->living, 0);
        ASSERT_EQ(inCallbacks->destroyedBy.load(), std::this_thread::get_id());
        ASSERT_EQ(finished.state(), State::succeeded);
        ASSERT_EQ(finished.get(), 7);
        ASSERT_THROW(failed.get(), std::runtime_error);
        ASSERT_EQ(running.state(), State::cancelled);
        ASSERT_EQ(waiting.state(), State::cancelled);
        waiting.wait();
        ASSERT_TRUE(waiting.waitFor(1s));
        ASSERT_FALSE(waiting.cancel());
        waiting.cancelAndWait();
        ASSERT_THROW(waiting.get(), Cancelled);
        ASSERT_THROW(finished.onFailure([](std::exception_ptr) {}), PoolClosed);
        ASSERT_TRUE(kept.stopRequested());
        ASSERT_FALSE(kept.sleepFor(1h));
        ASSERT_THROW(kept.throwIfStopRequested(), Cancelled);
    }
}

TEST(Destroying, DestructorsOfCapturedObjectsMayUseThePool) {
    struct Curious {
        Pool* pool;
        std::string* log;
        Curious(Pool* p, std::string* l) : pool(p), log(l) {}
        Curious(Curious&& other) noexcept : pool(std::exchange(other.pool, nullptr)), log(other.log) {}
        ~Curious() {
            if (!pool) return;
            *log += messageOfThrown<PoolClosed>([&] { pool->submit([] {}); }) + ";";
            *log += messageOfThrown<WaitInsideTask>([&] { pool->waitForAll(); }) + ";";
            *log += std::to_string(pool->runningTasks().size()) + ";";
        }
    };
    std::string log;
    {
        Pool pool(1);
        Gate started, gate;
        pool.submit([&] {
            started.open();
            gate.wait();
        });
        started.wait();
        pool.submit([curious = Curious(&pool, &log)] {});
        EXPECT_FALSE(pool.shutdownFor(Shutdown::cancel, 0s));
        gate.open();
    }
    EXPECT_EQ(log, "the pool is shutting down and takes no new tasks;a task cannot wait for all tasks of its own pool, nor "
                   "shut it down: it is one of them;1;");
}

TEST(Destroying, FinishedTasksLeaveNothing) {
    const auto record = std::make_shared<Tracked::Record>();
    Pool pool(1);
    for (int i = 0; i < 1000; ++i) {
        pool.submit([record] { return Tracked(record); });
        pool.submit([record] { return Tracked(record); }).onSuccess([](Tracked) {});
    }
    pool.waitForAll();
    pool.dispatch();
    EXPECT_EQ(record->living, 0);
}

TEST(FatalDeathTest, PoolDestroyedByItsOwnTask) {
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    EXPECT_EXIT(
        {
            auto pool = std::make_shared<Pool>(1);
            Pool& reference = *pool;
            Gate gate;
            reference.submit([&gate, pool]() mutable {
                gate.wait();
                pool.reset();
            });
            pool.reset();
            gate.open();
            std::this_thread::sleep_for(patience);
        },
        ::testing::KilledBySignal(SIGABRT), "background: a pool was destroyed by one of its own tasks");
}

TEST(FatalDeathTest, ScopeDestroyedByATaskOfThePool) {
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    EXPECT_EXIT(
        {
            Pool pool(2);
            pool.submit([&] {
                const ScopedTask scope = pool.submit([](Token token) { token.sleepFor(patience); });
            });
            std::this_thread::sleep_for(patience);
        },
        ::testing::KilledBySignal(SIGABRT),
        "background: a ScopedTask was destroyed by a task of the same pool, which cannot wait for it");
}

}  // namespace
