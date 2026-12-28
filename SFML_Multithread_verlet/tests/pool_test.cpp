#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <ctime>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "verlet/task_pool.hpp"

using verlet::TaskPool;

namespace {

TEST(TaskPool, RunsEveryTaskExactlyOnce) {
    for (const unsigned threads : {1u, 2u, 3u, 4u, 7u, 16u}) {
        TaskPool pool(threads);
        EXPECT_EQ(pool.size(), threads);
        for (const std::size_t tasks : {0u, 1u, 2u, 15u, 1000u}) {
            std::vector<std::atomic<int>> calls(tasks);
            pool.run(tasks, [&](std::size_t i) { ++calls[i]; });
            for (const auto& count : calls) EXPECT_EQ(count, 1);
        }
    }
}

TEST(TaskPool, RangesDependOnTheGrainOnly) {
    for (const unsigned threads : {1u, 5u}) {
        TaskPool pool(threads);
        std::vector<std::atomic<std::size_t>> ends(4);
        pool.for_ranges(10, 3, [&](std::size_t begin, std::size_t end) { ends[begin / 3] = end; });
        EXPECT_EQ(ends[0], 3u);
        EXPECT_EQ(ends[1], 6u);
        EXPECT_EQ(ends[2], 9u);
        EXPECT_EQ(ends[3], 10u);
        pool.for_ranges(0, 3, [](std::size_t, std::size_t) { FAIL() << "nothing to do"; });
    }
}

TEST(TaskPool, OneThreadStaysInTheCaller) {
    TaskPool pool(1);
    const std::thread::id caller = std::this_thread::get_id();
    pool.run(100, [&](std::size_t) { EXPECT_EQ(std::this_thread::get_id(), caller); });
}

TEST(TaskPool, RefusesImpossibleNumbersOfThreads) {
    EXPECT_THROW(TaskPool(0), std::invalid_argument);
    EXPECT_THROW(TaskPool(TaskPool::max_threads + 1), std::invalid_argument);
    EXPECT_GE(TaskPool::hardware_threads(), 1u);
    EXPECT_LE(TaskPool::hardware_threads(), TaskPool::max_threads);
}

TEST(TaskPool, ExceptionReachesTheCallerOnceAndThePoolStaysUsable) {
    for (const unsigned threads : {1u, 4u}) {
        TaskPool pool(threads);
        for (int round = 0; round < 50; ++round) {
            try {
                pool.run(64, [](std::size_t i) {
                    if (i % 8 == 5) throw std::runtime_error("task " + std::to_string(i));
                });
                FAIL() << "the exception was lost";
            } catch (const std::runtime_error& error) {
                EXPECT_EQ(std::string(error.what()).rfind("task ", 0), 0u);
            }
            std::atomic<int> calls{0};
            EXPECT_NO_THROW(pool.run(64, [&](std::size_t) { ++calls; }));
            EXPECT_EQ(calls, 64);
        }
    }
}

TEST(TaskPool, CanEndRightAfterAnException) {
    for (int round = 0; round < 100; ++round) {
        TaskPool pool(3);
        EXPECT_THROW(pool.run(10, [](std::size_t) { throw 42; }), int);
    }
}

TEST(TaskPool, RunInsideATaskWorks) {
    TaskPool pool(4);
    std::atomic<int> calls{0};
    pool.run(8, [&](std::size_t) { pool.run(8, [&](std::size_t) { ++calls; }); });
    EXPECT_EQ(calls, 64);
}

TEST(TaskPool, SeveralThreadsMayShareAPool) {
    TaskPool pool(3);
    std::atomic<int> calls{0};
    std::vector<std::thread> users;
    for (int u = 0; u < 4; ++u) {
        users.emplace_back([&] {
            for (int round = 0; round < 50; ++round) pool.run(20, [&](std::size_t) { ++calls; });
        });
    }
    for (std::thread& user : users) user.join();
    EXPECT_EQ(calls, 4 * 50 * 20);
}

TEST(TaskPool, BatchesOfSeveralThreadsNeverMix) {
    // Also when there is only one thread or one task, and nothing has to be shared out.
    for (const unsigned threads : {1u, 3u}) {
        for (const std::size_t tasks : {std::size_t{1}, std::size_t{5}}) {
            TaskPool pool(threads);
            std::atomic<int> batches_inside{0};
            std::atomic<bool> mixed{false};
            std::vector<std::thread> users;
            for (int u = 0; u < 3; ++u) {
                users.emplace_back([&, u] {
                    for (int round = 0; round < 30; ++round) {
                        pool.run(tasks, [&](std::size_t) {
                            const int mine = 1 << (4 * u);  // one hexadecimal digit per user
                            const int before = batches_inside.fetch_add(mine);
                            if ((before & ~(15 * mine)) != 0) mixed = true;
                            std::this_thread::yield();
                            batches_inside -= mine;
                        });
                    }
                });
            }
            for (std::thread& user : users) user.join();
            EXPECT_FALSE(mixed) << threads << " threads, " << tasks << " tasks";
        }
    }
}

TEST(TaskPool, TasksMayUseAnotherPoolAndComeBack) {
    TaskPool outer(3);
    TaskPool inner(1);
    std::atomic<int> calls{0};
    outer.run(4, [&](std::size_t) {
        inner.run(2, [&](std::size_t) { outer.run(2, [&](std::size_t) { ++calls; }); });
    });
    EXPECT_EQ(calls, 4 * 2 * 2);
}

TEST(TaskPool, TheEndWaitsForARunInAnotherThread) {
    for (int round = 0; round < 20; ++round) {
        auto pool = std::make_unique<TaskPool>(1 + round % 3);
        std::atomic<bool> started{false};
        std::atomic<int> finished{0};
        std::thread user([&, p = pool.get()] {
            p->run(6, [&](std::size_t) {
                started = true;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                ++finished;
            });
        });
        while (!started) std::this_thread::yield();
        pool.reset();
        EXPECT_EQ(finished, 6);
        user.join();
    }
}

TEST(TaskPool, TheLargestNumberOfThreadsWorks) {
    TaskPool pool(TaskPool::max_threads);
    std::atomic<int> calls{0};
    for (int round = 0; round < 20; ++round) pool.run(1000, [&](std::size_t) { ++calls; });
    EXPECT_EQ(calls, 20000);
    EXPECT_THROW(pool.run(1000, [](std::size_t) { throw 1; }), int);
}

TEST(TaskPool, SurvivesAThousandLives) {
    for (int i = 0; i < 1000; ++i) {
        TaskPool pool(static_cast<unsigned>(1 + i % 5));
        if (i % 3 == 0) continue;  // ends without ever having worked
        std::atomic<int> calls{0};
        pool.run(static_cast<std::size_t>(i % 7), [&](std::size_t) { ++calls; });
        EXPECT_EQ(calls, i % 7);
    }
}

TEST(TaskPool, IdleWorkersSleep) {
    TaskPool pool(4);
    pool.run(100, [](std::size_t) {});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    // Processor time of the whole process, so a busy machine does not disturb this test.
    const std::clock_t before = std::clock();
    std::this_thread::sleep_for(std::chrono::seconds(1));
    const double used = static_cast<double>(std::clock() - before) / CLOCKS_PER_SEC;
    EXPECT_LT(used, 0.05);
}

}  // namespace
