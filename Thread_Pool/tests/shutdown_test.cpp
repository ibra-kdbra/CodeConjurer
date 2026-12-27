#include <atomic>

#include "support.hpp"

using namespace std::chrono_literals;

TEST(Shutdown, TheDestructorFinishesQueuedJobs) {
    std::atomic<int> count{0};
    {
        crew::Pool pool(2);
        for (int i = 0; i < 1000; ++i) pool.post([&] { ++count; });
    }
    EXPECT_EQ(count, 1000);
}

TEST(Shutdown, DestructionAlwaysReturns) {
    for (int round = 0; round < 3000; ++round) {
        const int threads = 1 + round % 8;
        std::atomic<int> count{0};
        int expected = 0;
        {
            crew::Pool pool(options(threads, 16));
            switch (round / 8 % 3) {
            case 0: break; // idle, or not even fully started
            case 1:        // busy
                pool.post([&] { ++count; });
                expected = 1;
                break;
            default: // with a full queue
                for (int i = 0; i < 16; ++i) pool.post([&] { ++count; });
                expected = 16;
            }
        }
        ASSERT_EQ(count, expected);
    }
}

TEST(Shutdown, FinishRunsWhatIsQueuedAndWhatJobsAdd) {
    crew::Pool pool(2);
    std::atomic<int> count{0};
    std::function<void(int)> chain = [&](int rest) {
        ++count;
        if (rest > 0) pool.post(std::cref(chain), rest - 1);
    };
    for (int i = 0; i < 10; ++i) pool.post(std::cref(chain), 100);
    pool.finish();
    EXPECT_EQ(count, 10 * 101);
    pool.finish(); // again
    EXPECT_EQ(pool.discard(), 0u);
    pool.wait_idle();
}

TEST(Shutdown, WorkersStayForJobsThatAreStillToCome) {
    // The last running job adds jobs that need all workers at the same time.
    crew::Pool pool(4);
    Gate closing;
    Gate together(4);
    pool.post([&] {
        closing.wait();
        for (int i = 0; i < 4; ++i) pool.post([&] { together.arrive_and_wait(); });
    });
    std::thread finishing([&] { pool.finish(); });
    wait_until([&] {
        try {
            pool.post([] {});
            return false;
        } catch (const crew::PoolClosed&) {
            return true;
        }
    });
    closing.arrive();
    finishing.join();
}

TEST(Shutdown, NothingCanBeSubmittedAfterwards) {
    crew::Pool pool(2);
    pool.finish();
    EXPECT_THROW(pool.post([] {}), crew::PoolClosed);
    EXPECT_THROW((void)pool.submit([] { return 1; }), crew::PoolClosed);
    EXPECT_THROW((void)pool.try_post([] {}), crew::PoolClosed);
    EXPECT_THROW((void)pool.try_submit([] {}), crew::PoolClosed);
    EXPECT_THROW((void)pool.post_for(1h, [] {}), crew::PoolClosed);
    EXPECT_THROW((void)pool.submit_for(1h, [] {}), crew::PoolClosed);
    EXPECT_THROW(pool.parallel_for(0, 10, [](int) { ADD_FAILURE(); }), crew::PoolClosed);
    EXPECT_EQ(pool.queued(), 0u);
}

TEST(Shutdown, DiscardCountsAndReleasesTheQueuedJobs) {
    crew::Pool pool(2);
    Hold hold(pool, 2);
    const auto captured = std::make_shared<int>(0);
    std::vector<std::future<void>> futures;
    for (int i = 0; i < 20; ++i) futures.push_back(pool.submit([captured] { ADD_FAILURE(); }));
    for (int i = 0; i < 17; ++i) pool.post([captured] { ADD_FAILURE(); });
    auto with_follow_up =
        pool.submit(crew::followed_by([captured] { ADD_FAILURE(); }, [](const crew::Outcome<void>&) { ADD_FAILURE(); }));
    EXPECT_EQ(captured.use_count(), 1 + 38);

    std::size_t discarded = 0;
    std::thread discarding([&] { discarded = pool.discard(); });
    // Nobody waits for ever, although the workers are still busy.
    for (std::future<void>& future : futures) EXPECT_THROW(future.get(), crew::JobDiscarded);
    EXPECT_THROW(with_follow_up.get(), crew::JobDiscarded);
    hold.release();
    discarding.join();
    EXPECT_EQ(discarded, 38u);
    EXPECT_EQ(captured.use_count(), 1);
    EXPECT_FALSE(pool.take_exception());
}

TEST(Shutdown, DiscardOverrulesFinish) {
    crew::Pool pool(1);
    Hold hold(pool);
    for (int i = 0; i < 10; ++i) pool.post([] { ADD_FAILURE(); });
    std::thread finishing([&] {
        pool.finish();
        EXPECT_EQ(pool.running(), 0u);
    });
    wait_until([&] {
        try {
            pool.post([] { ADD_FAILURE(); });
            return false;
        } catch (const crew::PoolClosed&) {
            return true;
        }
    });
    const std::size_t queued = pool.queued();
    EXPECT_GE(queued, 10u);
    std::size_t discarded = 0;
    std::thread discarding([&] { discarded = pool.discard(); });
    wait_until([&] { return pool.queued() == 0; });
    hold.release();
    finishing.join();
    discarding.join();
    EXPECT_EQ(discarded, queued);
}

TEST(Shutdown, ByManyThreadsAtOnce) {
    for (int round = 0; round < 200; ++round) {
        crew::Pool pool(1 + round % 4);
        std::atomic<std::size_t> ran{0};
        std::atomic<std::size_t> discarded{0};
        for (int i = 0; i < 50; ++i) pool.post([&] { ++ran; });
        std::vector<std::thread> threads;
        for (int i = 0; i < 4; ++i)
            threads.emplace_back([&, i] {
                if (i % 2 == 0)
                    pool.finish();
                else
                    discarded += pool.discard();
                // Every call returns only after the end.
                EXPECT_EQ(pool.running(), 0u);
                EXPECT_EQ(pool.queued(), 0u);
            });
        for (std::thread& thread : threads) thread.join();
        ASSERT_EQ(ran + discarded, 50u);
    }
}

TEST(Shutdown, InsideAJobIsAnErrorThatChangesNothing) {
    crew::Pool pool(2);
    EXPECT_THROW(pool.submit([&] { pool.finish(); }).get(), crew::WaitsForItself);
    EXPECT_THROW(pool.submit([&] { pool.discard(); }).get(), std::logic_error);
    EXPECT_EQ(pool.submit([] { return 1; }).get(), 1);
}

TEST(Shutdown, AfterDiscardJobsCannotSubmitEither) {
    crew::Pool pool(1);
    Gate discarded;
    auto job = pool.submit([&] {
        discarded.wait();
        pool.post([] { ADD_FAILURE(); });
    });
    wait_until([&] { return pool.running() == 1; });
    pool.post([] { ADD_FAILURE(); });
    std::thread discarding([&] { EXPECT_EQ(pool.discard(), 1u); });
    wait_until([&] { return pool.queued() == 0; });
    discarded.arrive();
    EXPECT_THROW(job.get(), crew::PoolClosed);
    discarding.join();
}

TEST(Shutdown, ReleasesAJobThatAwaitsADiscardedOne) {
    crew::Pool pool(2);
    Gate begun;
    Gate submitted;
    std::shared_future<int> second;
    auto first = pool.submit([&] {
        begun.arrive();
        submitted.wait();
        return pool.await(second);
    });
    begun.wait();
    Hold hold(pool);
    second = pool.submit([] { return 1; }).share();
    std::size_t discarded = 0;
    std::thread discarding([&] { discarded = pool.discard(); });
    wait_until([&] { return pool.queued() == 0; });
    submitted.arrive();
    EXPECT_THROW(first.get(), crew::JobDiscarded);
    hold.release();
    discarding.join();
    EXPECT_EQ(discarded, 1u);
}

TEST(Shutdown, ReleasesBlockedSubmitters) {
    for (const bool discard : {false, true}) {
        crew::Pool pool(options(1, 1));
        Hold hold(pool);
        pool.post([] {});
        std::atomic<int> released{0};
        std::vector<std::thread> threads;
        for (int i = 0; i < 4; ++i)
            threads.emplace_back([&, i] {
                const auto job = [] { ADD_FAILURE(); };
                switch (i) {
                case 0: EXPECT_THROW(pool.post(job), crew::PoolClosed); break;
                case 1: EXPECT_THROW((void)pool.submit(job), crew::PoolClosed); break;
                case 2: EXPECT_THROW((void)pool.post_for(1h, job), crew::PoolClosed); break;
                default: EXPECT_THROW((void)pool.submit_for(1h, job), crew::PoolClosed);
                }
                ++released;
            });
        wait_until([&] { return pool.waiting() == 4; });
        EXPECT_EQ(released, 0);
        std::thread ending([&] { discard ? static_cast<void>(pool.discard()) : pool.finish(); });
        wait_until([&] { return released == 4; }); // while the only worker is still busy
        hold.release();
        ending.join();
        for (std::thread& thread : threads) thread.join();
    }
}

TEST(Shutdown, TheDestructorWaitsForBlockedThreads) {
    for (int round = 0; round < 500; ++round) {
        auto pool = std::make_unique<crew::Pool>(options(1, 1));
        Hold hold(*pool);
        pool->post([] {});
        std::vector<std::thread> threads;
        for (int i = 0; i < 4; ++i)
            threads.emplace_back([i, target = pool.get()] {
                if (i == 0) return target->wait_idle();
                try {
                    target->post([] {});
                } catch (const crew::PoolClosed&) {
                }
            });
        wait_until([&] { return pool->waiting() == 4; });
        std::thread releasing([&] { hold.release(); });
        pool.reset(); // while the four are still inside
        releasing.join();
        for (std::thread& thread : threads) thread.join();
    }
}
