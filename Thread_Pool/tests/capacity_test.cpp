#include <atomic>

#include "support.hpp"

using namespace std::chrono_literals;

TEST(Capacity, SubmittersFromOutsideNeverExceedIt) {
    crew::Pool pool(options(3, 7));
    std::atomic<int> ran{0};
    std::atomic<bool> done{false};
    std::thread observer([&] {
        while (!done) {
            EXPECT_LE(pool.queued(), 7u);
            std::this_thread::yield();
        }
    });
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&, t] {
            for (int i = 0; i < 1500; ++i) {
                const auto job = [&] {
                    // Inside a job the limit can be looked at, too.
                    EXPECT_LE(pool.queued(), 7u);
                    ++ran;
                };
                switch (t) {
                case 0: pool.post(job); break;
                case 1: pool.submit(job).get(); break;
                case 2: EXPECT_TRUE(pool.post_for(1h, job)); break;
                default:
                    while (!pool.try_post(job)) std::this_thread::yield();
                }
            }
        });
    for (std::thread& thread : threads) thread.join();
    pool.wait_idle();
    done = true;
    observer.join();
    EXPECT_EQ(ran, 6000);
}

TEST(Capacity, AFullQueueBlocksUntilThereIsRoom) {
    crew::Pool pool(options(1, 2));
    Hold hold(pool);
    pool.post([] {});
    pool.post([] {});
    std::atomic<bool> taken{false};
    std::thread submitter([&] {
        pool.post([] {});
        taken = true;
    });
    wait_until([&] { return pool.waiting() == 1; });
    EXPECT_FALSE(taken);
    EXPECT_EQ(pool.queued(), 2u);
    hold.release();
    submitter.join();
    EXPECT_TRUE(taken);
}

TEST(Capacity, WhatIsNotTakenStaysUntouched) {
    crew::Pool pool(options(1, 1));
    Hold hold(pool);
    pool.post([] {});

    Travels travels;
    Traveller callable(travels);
    auto argument = std::make_unique<int>(5);
    const auto job = [](Traveller&& c, std::unique_ptr<int> p) { return c() + *p; };
    EXPECT_FALSE(pool.try_submit(job, std::move(callable), std::move(argument)));
    EXPECT_FALSE(pool.submit_for(2ms, job, std::move(callable), std::move(argument)));
    EXPECT_FALSE(pool.try_post(std::move(callable)));
    EXPECT_FALSE(pool.post_for(2ms, std::move(callable)));
    EXPECT_FALSE(pool.post_for(-1h, std::move(callable)));
    EXPECT_EQ(travels.copies + travels.moves, 0);
    ASSERT_TRUE(argument);

    hold.release();
    auto future = pool.submit_for(1h, job, std::move(callable), std::move(argument));
    ASSERT_TRUE(future);
    EXPECT_EQ(future->get(), 47);
    EXPECT_FALSE(argument);
}

TEST(Capacity, WaitingWithATimeLimitTakesAPlaceThatBecomesFree) {
    crew::Pool pool(options(1, 1));
    Hold hold(pool);
    pool.post([] {});
    std::future<int> result;
    std::thread submitter([&] { result = pool.submit_for(std::chrono::hours::max(), [] { return 3; }).value(); });
    wait_until([&] { return pool.waiting() == 1; });
    hold.release();
    submitter.join();
    EXPECT_EQ(result.get(), 3);
}

TEST(Capacity, WorkersMayExceedItUnlessTheyTry) {
    constexpr int workers = 4;
    crew::Pool pool(options(workers, 2));
    Gate all(workers);
    std::atomic<int> ran{0};
    std::vector<std::future<void>> jobs;
    for (int i = 0; i < workers; ++i)
        jobs.push_back(pool.submit([&] {
            all.arrive_and_wait(); // no worker is free, so nobody can make room
            for (int k = 0; k < 25; ++k) pool.post([&] { ++ran; });
        }));
    for (std::future<void>& job : jobs) job.get();
    pool.wait_idle();
    EXPECT_EQ(ran, workers * 25);
}

TEST(Capacity, OneWorkerAloneIsRefusedByTryAndNotByPost) {
    crew::Pool pool(options(1, 2));
    pool.submit([&] {
            EXPECT_TRUE(pool.try_post([] {}));
            EXPECT_TRUE(pool.try_post([] {}));
            EXPECT_FALSE(pool.try_post([] {}));
            EXPECT_FALSE(pool.try_submit([] {}));
            EXPECT_FALSE(pool.post_for(1ms, [] {}));
            for (int i = 0; i < 10; ++i) pool.post([] {});
            EXPECT_EQ(pool.queued(), 12u);
        }).get();
    pool.wait_idle();
}

TEST(Capacity, RecursionAndLoopsWorkWithTheSmallestQueue) {
    crew::Pool pool(options(1, 1));
    std::function<int(int)> count = [&](int depth) -> int {
        if (depth == 0) return 1;
        auto left = pool.submit(std::cref(count), depth - 1);
        auto right = pool.submit(std::cref(count), depth - 1);
        return pool.await(left) + pool.await(right);
    };
    EXPECT_EQ(pool.submit(std::cref(count), 10).get(), 1024);
    Hold hold(pool);
    pool.post([] {}); // full
    std::atomic<int> visited{0};
    pool.parallel_for(0, 100, [&](int) { ++visited; });
    EXPECT_EQ(visited, 100);
    EXPECT_EQ(pool.queued(), 1u);
    hold.release();
}
