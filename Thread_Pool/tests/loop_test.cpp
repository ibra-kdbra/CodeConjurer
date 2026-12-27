#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <map>
#include <numeric>
#include <set>

#include "support.hpp"

TEST(ParallelFor, VisitsEveryIndexOnce) {
    for (int threads : {1, 2, 3, 8}) {
        crew::Pool pool(threads);
        for (int first : {-5, 0, 7})
            for (int length : {0, 1, 2, 3, 7, 64, 65, 1000})
                for (int block : {0, 1, 2, 3, 63, 64, 1000, 5000}) {
                    std::vector<std::atomic<int>> visits(static_cast<std::size_t>(length));
                    const auto body = [&](int i) { ++visits.at(static_cast<std::size_t>(i - first)); };
                    pool.parallel_for(first, first + length, body, block == 0 ? crew::automatic : crew::Count(block));
                    for (const std::atomic<int>& count : visits) ASSERT_EQ(count, 1);
                }
    }
}

TEST(ParallelBlocks, CoverTheRangeWithoutGap) {
    crew::Pool pool(3);
    for (unsigned length : {1u, 10u, 100u, 101u})
        for (unsigned block : {0u, 1u, 7u, 100u, 200u}) {
            std::mutex mutex;
            std::map<unsigned, unsigned> blocks;
            pool.parallel_blocks(
                20u, 20u + length,
                [&](unsigned begin, unsigned end) {
                    const std::lock_guard lock(mutex);
                    EXPECT_TRUE(blocks.emplace(begin, end).second);
                },
                block == 0 ? crew::automatic : crew::Count(block));
            unsigned expected = 20;
            for (const auto& [begin, end] : blocks) {
                EXPECT_EQ(begin, expected);
                EXPECT_LT(begin, end);
                if (block != 0) { EXPECT_TRUE(end - begin == block || (end == 20 + length && end - begin < block)); }
                expected = end;
            }
            EXPECT_EQ(expected, 20 + length);
        }
}

TEST(ParallelFor, EmptyAndReversedRangesDoNothing) {
    crew::Pool pool(2);
    const auto never = [](auto) { ADD_FAILURE(); };
    pool.parallel_for(0, 0, never);
    pool.parallel_for(5, -5, never);
    pool.parallel_for(9u, 3u, never);
    pool.parallel_for(std::numeric_limits<std::int64_t>::max(), std::numeric_limits<std::int64_t>::min(), never);
    pool.parallel_blocks(3, 3, [](int, int) { ADD_FAILURE(); });
}

template <class Index>
void check_limits(crew::Pool& pool) {
    using Limits = std::numeric_limits<Index>;
    for (const bool at_the_top : {true, false})
        for (int block : {0, 1, 3}) {
            // The last value of a type cannot belong to a half-open range.
            const Index first = at_the_top ? static_cast<Index>(Limits::max() - 10) : Limits::min();
            const Index last = at_the_top ? Limits::max() : static_cast<Index>(Limits::min() + 10);
            std::mutex mutex;
            std::multiset<Index> visited;
            pool.parallel_for(
                first, last,
                [&](Index i) {
                    const std::lock_guard lock(mutex);
                    visited.insert(i);
                },
                block == 0 ? crew::automatic : crew::Count(block));
            std::multiset<Index> expected;
            for (Index i = first; i != last; ++i) expected.insert(i);
            ASSERT_EQ(visited, expected);
            ASSERT_EQ(visited.size(), 10u);
        }
}

TEST(ParallelFor, WorksAtTheLimitsOfEveryType) {
    crew::Pool pool(3);
    check_limits<std::int8_t>(pool);
    check_limits<std::uint8_t>(pool);
    check_limits<std::int16_t>(pool);
    check_limits<std::uint16_t>(pool);
    check_limits<std::int32_t>(pool);
    check_limits<std::uint32_t>(pool);
    check_limits<std::int64_t>(pool);
    check_limits<std::uint64_t>(pool);
    check_limits<long long>(pool);
    check_limits<unsigned long long>(pool);

    // A whole small type.
    std::vector<std::atomic<int>> visits(256);
    pool.parallel_for(std::int8_t{-128}, std::int8_t{127}, [&](std::int8_t i) { ++visits[static_cast<std::size_t>(i + 128)]; });
    EXPECT_EQ(std::accumulate(visits.begin(), visits.end(), 0), 255);
}

// The widest range there is. Its length needs all 64 bits.
TEST(ParallelBlocks, TheWholeRangeOfA64BitType) {
    crew::Pool pool(3);
    using Limits = std::numeric_limits<std::int64_t>;
    std::mutex mutex;
    std::map<std::int64_t, std::int64_t> blocks;
    const auto collect = [&](std::int64_t begin, std::int64_t end) {
        const std::lock_guard lock(mutex);
        blocks[begin] = end;
    };
    pool.parallel_blocks(Limits::min(), Limits::max(), collect);
    pool.parallel_blocks(Limits::min(), Limits::max(), collect, std::int64_t{1} << 62);
    pool.parallel_blocks(Limits::min(), Limits::max(), collect, std::numeric_limits<std::uint64_t>::max());
    blocks.clear();
    pool.parallel_blocks(Limits::min(), Limits::max(), collect, std::int64_t{1} << 60);
    EXPECT_EQ(blocks.size(), 16u);
    std::int64_t expected = Limits::min();
    for (const auto& [begin, end] : blocks) {
        EXPECT_EQ(begin, expected);
        expected = end;
    }
    EXPECT_EQ(expected, Limits::max());
    // An early end of a loop with 2^64 - 1 blocks.
    std::atomic<int> calls{0};
    EXPECT_THROW(pool.parallel_for(Limits::min(), Limits::max(), [&](std::int64_t) { if (++calls > 100) throw 1; }, 1), int);
}

TEST(ParallelFor, EndsOfDifferentTypes) {
    crew::Pool pool(2);
    std::vector<int> values(500);
    pool.parallel_for(0, values.size(), [&](std::size_t i) { values[i] = static_cast<int>(i); });
    EXPECT_EQ(std::accumulate(values.begin(), values.end(), 0), 500 * 499 / 2);
    const auto never = [](auto) { ADD_FAILURE(); };
    // -1 would become the largest number of the common type.
    EXPECT_THROW(pool.parallel_for(-1, values.size(), never), std::invalid_argument);
    EXPECT_THROW(pool.parallel_for(0u, -1, never), std::invalid_argument);
    std::atomic<long long> sum{0};
    pool.parallel_for(-2, 3LL, [&](long long i) { sum += i; });
    EXPECT_EQ(sum, 0);
    EXPECT_THROW(pool.parallel_for(0, 5, never, 0), std::invalid_argument); // block size
    EXPECT_THROW(pool.parallel_for(0, 5, never, -1), std::invalid_argument);
}

TEST(ParallelFor, TheCallerAloneIsEnough) {
    crew::Pool pool(2);
    Hold hold(pool, 2);
    const std::thread::id caller = std::this_thread::get_id();
    int visited = 0; // not atomic, because nobody else takes part
    pool.parallel_for(0, 1000, [&](int) {
        EXPECT_EQ(std::this_thread::get_id(), caller);
        ++visited;
    });
    EXPECT_EQ(visited, 1000);
    EXPECT_EQ(pool.queued(), 0u);
    hold.release();
}

TEST(ParallelFor, FreeWorkersTakePart) {
    crew::Pool pool(3);
    Gate together(4); // three workers and the caller
    std::mutex mutex;
    std::set<std::thread::id> threads;
    pool.parallel_for(0, 4, [&](int) {
        together.arrive_and_wait();
        const std::lock_guard lock(mutex);
        threads.insert(std::this_thread::get_id());
    }, 1);
    EXPECT_EQ(threads.size(), 4u);
    EXPECT_EQ(threads.count(std::this_thread::get_id()), 1u);
}

TEST(ParallelFor, TheFirstExceptionArrivesAfterAllBodiesHaveEnded) {
    crew::Pool pool(4);
    for (int round = 0; round < 300; ++round) {
        std::atomic<int> active{0};
        std::atomic<int> started{0};
        std::vector<int> local(1000);
        const auto captured = std::make_shared<int>(0);
        try {
            pool.parallel_for(
                0, 1000,
                [&, captured](int i) {
                    ++active;
                    ++started;
                    local[static_cast<std::size_t>(i)] = 1; // would be a write into a dead object after a return too early
                    --active;
                    if (i == round) throw std::runtime_error("index " + std::to_string(i));
                },
                1);
            ADD_FAILURE();
        } catch (const std::runtime_error& error) {
            EXPECT_EQ(error.what(), "index " + std::to_string(round));
        }
        ASSERT_EQ(active, 0);
        ASSERT_EQ(captured.use_count(), 1);
        ASSERT_EQ(started, std::accumulate(local.begin(), local.end(), 0));
    }
    pool.wait_idle();
    EXPECT_FALSE(pool.take_exception());
}

TEST(ParallelFor, BlocksAfterAnExceptionAreSkipped) {
    crew::Pool pool(1);
    Hold hold(pool); // the caller is alone, so the order is known
    int calls = 0;
    EXPECT_THROW(pool.parallel_for(0, 1000, [&](int i) { ++calls; if (i == 9) throw 1; }, 1), int);
    EXPECT_EQ(calls, 10);
    hold.release();
}

TEST(ParallelFor, AnExceptionStopsTheOtherThreads) {
    std::atomic<int> calls{0};
    Gate together(2);
    const std::thread::id caller = std::this_thread::get_id();
    crew::Pool pool(1);
    EXPECT_THROW(pool.parallel_for(0, 1000, [&](int) {
        ++calls;
        together.arrive_and_wait(); // the caller and the worker have one index each
        if (std::this_thread::get_id() != caller) throw 1;
        wait_until([&] { return pool.running() == 0; }); // the worker has given up, so the caller has to, too
    }, 1), int);
    EXPECT_EQ(calls, 2);
}

TEST(ParallelFor, TheCallerWaitsForRunningBodiesBeforeItThrows) {
    std::atomic<bool> ended{false};
    std::atomic<bool> returned{false};
    Gate together(2);
    const std::thread::id caller = std::this_thread::get_id();
    crew::Pool pool(1);
    EXPECT_THROW(pool.parallel_for(0, 2, [&](int) {
        together.arrive_and_wait();
        if (std::this_thread::get_id() == caller) throw 1;
        wait_until([&] { return pool.waiting() == 1 || returned; }); // the caller is blocked now, as it should be
        ended = true;
    }, 1), int);
    EXPECT_TRUE(ended);
    returned = true;
}

TEST(ParallelFor, ManyExceptionsAtOnce) {
    crew::Pool pool(3);
    for (int round = 0; round < 300; ++round) {
        Gate together(4);
        try {
            pool.parallel_for(0, 4, [&](int i) {
                together.arrive_and_wait();
                throw i;
            }, 1);
            ADD_FAILURE();
        } catch (int index) {
            EXPECT_TRUE(index >= 0 && index < 4);
        }
    }
}

TEST(ParallelFor, NestedAndFromJobs) {
    for (int threads : {1, 2, 4}) {
        crew::Pool pool(threads);
        std::atomic<int> count{0};
        pool.parallel_for(0, 10, [&](int) {
            pool.parallel_for(0, 10, [&](int) { pool.parallel_for(0, 10, [&](int) { ++count; }, 1); }, 1);
        }, 1);
        EXPECT_EQ(count, 1000);
        std::vector<std::future<void>> jobs;
        for (int i = 0; i < 20; ++i)
            jobs.push_back(pool.submit([&] { pool.parallel_for(0, 100, [&](int) { ++count; }); }));
        for (std::future<void>& job : jobs) job.get();
        EXPECT_EQ(count, 3000);
    }
}

TEST(ParallelFor, BodiesMaySubmitAndAwait) {
    crew::Pool pool(2);
    std::atomic<int> count{0};
    pool.submit([&] {
            pool.parallel_for(0, 50, [&](int i) {
                count += pool.await(pool.submit([i] { return i; }));
            }, 1);
        }).get();
    EXPECT_EQ(count, 50 * 49 / 2);
}

TEST(ParallelFor, ByManyThreadsAtOnce) {
    crew::Pool pool(2);
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&] {
            for (int round = 0; round < 200; ++round) {
                std::vector<int> values(100, 1);
                pool.parallel_for(0, 100, [&](int i) { values[static_cast<std::size_t>(i)] *= 2; }, 5);
                ASSERT_EQ(std::accumulate(values.begin(), values.end(), 0), 200);
            }
        });
    for (std::thread& thread : threads) thread.join();
}

TEST(ParallelFor, HelpersAreNoJobsToTheOutside) {
    crew::Pool pool(2);
    Hold hold(pool, 2);
    pool.post([] { ADD_FAILURE(); });
    Gate inside;
    Gate seen;
    std::thread caller([&] {
        pool.parallel_for(0, 3, [&](int i) {
            if (i > 0) return;
            inside.arrive();
            seen.wait();
        }, 1);
    });
    inside.wait();
    EXPECT_EQ(pool.queued(), 1u);
    std::thread discarding([&] { EXPECT_EQ(pool.discard(), 1u); });
    wait_until([&] { return pool.queued() == 0; });
    seen.arrive(); // the loop still ends, although the pool is ending
    caller.join();
    hold.release();
    discarding.join();
}

TEST(ParallelFor, InsideARunningJobSurvivesDiscard) {
    crew::Pool pool(2);
    Gate begun;
    Gate go;
    std::atomic<int> count{0};
    auto job = pool.submit([&] {
        begun.arrive();
        go.wait();
        pool.parallel_for(0, 1000, [&](int) { ++count; });
    });
    begun.wait();
    pool.post([] {});
    Hold hold(pool);
    pool.post([] { ADD_FAILURE(); });
    std::thread discarding([&] { EXPECT_EQ(pool.discard(), 1u); });
    wait_until([&] { return pool.queued() == 0; });
    go.arrive();
    job.get();
    EXPECT_EQ(count, 1000);
    hold.release();
    discarding.join();
}
