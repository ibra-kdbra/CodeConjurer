#include <atomic>
#include <future>
#include <limits>

#include "support.hpp"

using namespace std::chrono_literals;

TEST(WaitIdle, ReturnsAtOnceIfNothingIsGoingOn) {
    crew::Pool pool(2);
    pool.wait_idle();
    EXPECT_TRUE(pool.wait_idle_for(0s));
    EXPECT_TRUE(pool.wait_idle_for(-1s));
}

TEST(WaitIdle, IncludesJobsOfJobsAndTheirCaptures) {
    crew::Pool pool(3);
    for (int round = 0; round < 200; ++round) {
        const auto captured = std::make_shared<int>(0);
        int plain[8] = {}; // no atomics: wait_idle() has to make the effects visible
        for (int i = 0; i < 4; ++i)
            pool.post([&, i, captured] {
                plain[i] = i + 1;
                pool.post([&, i, captured] { plain[i + 4] = plain[i] + 4; });
            });
        pool.wait_idle();
        for (int i = 0; i < 8; ++i) ASSERT_EQ(plain[i], i + 1);
        ASSERT_EQ(captured.use_count(), 1);
    }
}

TEST(WaitIdle, WithATimeLimit) {
    crew::Pool pool(1);
    Hold hold(pool);
    EXPECT_FALSE(pool.wait_idle_for(0s));
    EXPECT_FALSE(pool.wait_idle_for(5ms));
    // The result of a calculation that went wrong must not become a deadline somewhere in the past or future.
    const std::chrono::duration<double> no_number(std::numeric_limits<double>::quiet_NaN());
    EXPECT_FALSE(pool.wait_idle_for(no_number));
    EXPECT_FALSE(pool.wait_idle_for(-no_number));
    hold.release();
    EXPECT_TRUE(pool.wait_idle_for(std::chrono::hours::max())); // does not overflow
    Hold again(pool);
    std::thread releasing([&] { again.release(); });
    EXPECT_TRUE(pool.wait_idle_for(std::chrono::duration<double>(1e300)));
    releasing.join();
}

TEST(WaitIdle, ByManyThreadsAtOnce) {
    crew::Pool pool(2);
    Hold hold(pool, 2);
    std::atomic<bool> released{false};
    std::vector<std::thread> threads;
    for (int i = 0; i < 6; ++i)
        threads.emplace_back([&] {
            pool.wait_idle();
            EXPECT_TRUE(released);
        });
    wait_until([&] { return pool.waiting() == 6; });
    released = true;
    hold.release();
    for (std::thread& thread : threads) thread.join();
}

TEST(WaitIdle, InsideAJobIsAnError) {
    crew::Pool pool(2);
    EXPECT_THROW(pool.submit([&] { pool.wait_idle(); }).get(), crew::WaitsForItself);
    EXPECT_THROW(pool.submit([&] { return pool.wait_idle_for(1h); }).get(), std::logic_error);
    // Another pool is no problem.
    crew::Pool other(1);
    pool.submit([&] { other.wait_idle(); }).get();
}

namespace {

/// Sums first..last-1 by dividing it, with a job for every half.
long sum(crew::Pool& pool, long first, long last) {
    if (last - first == 1) return first;
    const long middle = first + (last - first) / 2;
    auto left = pool.submit([&pool, first, middle] { return sum(pool, first, middle); });
    auto right = pool.submit([&pool, middle, last] { return sum(pool, middle, last); });
    return pool.await(left) + pool.await(right);
}

} // namespace

TEST(Await, ARecursiveJobFinishesOnAnyPool) {
    for (int threads : {1, 2, 4}) {
        crew::Pool pool(threads);
        auto result = pool.submit([&] { return sum(pool, 0, 20000); });
        EXPECT_EQ(result.get(), 20000L * 19999 / 2) << threads;
    }
}

// The depth of the stack may follow the depth of the recursion, but not the number of jobs.
TEST(Await, TheStackStaysAsShallowAsTheRecursion) {
    crew::Pool pool(1);
    std::size_t deepest = 0;
    std::function<int(int)> count = [&](int depth) -> int {
        deepest = std::max(deepest, pool.running());
        if (depth == 0) return 1;
        auto left = pool.submit(std::cref(count), depth - 1);
        auto right = pool.submit(std::cref(count), depth - 1);
        return pool.await(left) + pool.await(right);
    };
    EXPECT_EQ(pool.submit(std::cref(count), 14).get(), 1 << 14);
    EXPECT_LE(deepest, 15u);
}

TEST(Await, WorksOutsideAndWithAllFutures) {
    crew::Pool pool(1);
    EXPECT_EQ(pool.await(pool.submit([] { return 3; })), 3); // not a job: just waits

    std::shared_future<int> shared = pool.submit([] { return 4; }).share();
    EXPECT_EQ(pool.await(shared), 4);
    EXPECT_EQ(pool.submit([&, shared] { return pool.await(shared); }).get(), 4);

    int variable = 0;
    pool.submit([&] {
            int& reference = pool.await(pool.submit([&]() -> int& { return variable; }));
            reference = 5;
            pool.await(pool.submit([] {})); // void
        }).get();
    EXPECT_EQ(variable, 5);

    EXPECT_THROW(pool.submit([&] { pool.await(pool.submit([] { throw 1; })); }).get(), int);
    EXPECT_THROW(pool.await(std::future<int>()), std::future_error);

    // A future whose value comes on demand, and one that is served by a thread outside of the pool.
    EXPECT_EQ(pool.submit([&] { return pool.await(std::async(std::launch::deferred, [] { return 6; })); }).get(), 6);
    std::promise<int> promise;
    Gate waiting;
    auto result = pool.submit([&] {
        waiting.arrive();
        return pool.await(promise.get_future());
    });
    waiting.wait();
    promise.set_value(7);
    EXPECT_EQ(result.get(), 7);
}

// The only worker waits for a job that somebody else submits later.
TEST(Await, NoticesJobsThatArriveMeanwhile) {
    crew::Pool pool(1);
    for (int round = 0; round < 300; ++round) {
        std::promise<int> promise;
        Gate waiting;
        auto result = pool.submit([&] {
            waiting.arrive();
            return pool.await(promise.get_future());
        });
        waiting.wait();
        pool.post([&] { promise.set_value(round); });
        ASSERT_EQ(result.get(), round);
    }
}
