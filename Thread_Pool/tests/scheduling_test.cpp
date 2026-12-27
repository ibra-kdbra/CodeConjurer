#include <atomic>
#include <ctime>
#include <numeric>

#include "support.hpp"

TEST(Order, OneWorkerStartsJobsInTheOrderOfSubmission) {
    crew::Pool pool(1);
    std::vector<int> order;
    for (int i = 0; i < 1000; ++i) pool.post([&order, i] { order.push_back(i); });
    pool.wait_idle();
    std::vector<int> expected(1000);
    std::iota(expected.begin(), expected.end(), 0);
    EXPECT_EQ(order, expected);
}

TEST(Order, AFollowUpComesBeforeTheNextJob) {
    crew::Pool pool(1);
    std::string order;
    Hold hold(pool);
    for (char c : {'a', 'b', 'c'})
        pool.post(crew::followed_by([&order, c] { order += c; }, [&order](const crew::Outcome<void>&) { order += '.'; }));
    hold.release();
    pool.wait_idle();
    EXPECT_EQ(order, "a.b.c.");
}

TEST(Distribution, ALongJobDelaysNobodyWhileAWorkerIsFree) {
    for (std::size_t workers : {2u, 4u}) {
        crew::Pool pool(workers);
        // All but one worker are busy, and jobs submitted before and after that have to run on the last one.
        std::vector<std::future<int>> results;
        for (int i = 0; i < 50; ++i) results.push_back(pool.submit([i] { return i; }));
        Hold hold(pool, workers - 1);
        for (int i = 50; i < 100; ++i) results.push_back(pool.submit([i] { return i; }));
        for (int i = 0; i < 100; ++i) EXPECT_EQ(results[static_cast<std::size_t>(i)].get(), i);
        // Only the held jobs are left. The last of the others counts for a moment after its future has become ready.
        wait_until([&] { return pool.running() == workers - 1; });
        hold.release();
    }
}

TEST(Distribution, AllWorkersWorkAtTheSameTime) {
    crew::Pool pool(8);
    Gate all(8); // opens only if all eight jobs run together
    for (int i = 0; i < 8; ++i) pool.post([&] { all.arrive_and_wait(); });
    pool.wait_idle();
}

// The wake-up must not get lost between "the queue is empty" and "go to sleep".
TEST(Distribution, NoJobIsForgotten) {
    crew::Pool pool(1);
    for (int i = 0; i < 20000; ++i) pool.submit([] {}).get();
    // The next job is submitted while the worker is just leaving the last one.
    for (int i = 0; i < 20000; ++i) {
        std::atomic<bool> ran{false};
        pool.post([&] { ran = true; });
        while (!ran) std::this_thread::yield();
    }
}

TEST(Distribution, ManyEmptyJobsAllRun) {
    crew::Pool pool(4);
    std::atomic<int> count{0};
    for (int i = 0; i < 20000; ++i) pool.post([&] { ++count; });
    pool.wait_idle();
    EXPECT_EQ(count, 20000);
}

TEST(Distribution, AnIdlePoolUsesNoProcessorTime) {
    crew::Pool pool(4);
    pool.wait_idle();
    const std::clock_t before = std::clock(); // of the whole process
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const double seconds = static_cast<double>(std::clock() - before) / CLOCKS_PER_SEC;
    EXPECT_LT(seconds, 0.1); // one thread that spins would need 0.3
}

TEST(Observers, TellWhatIsGoingOn) {
    crew::Pool pool(2);
    EXPECT_EQ(pool.thread_count(), 2u);
    EXPECT_EQ(pool.queued(), 0u);
    EXPECT_EQ(pool.running(), 0u);
    Hold hold(pool, 2);
    for (int i = 0; i < 5; ++i) pool.post([] {});
    EXPECT_EQ(pool.queued(), 5u);
    EXPECT_EQ(pool.running(), 2u);
    hold.release();
    pool.wait_idle();
    EXPECT_EQ(pool.queued(), 0u);
    EXPECT_EQ(pool.running(), 0u);
}

// Everything that belongs to a user may call the pool, so none of it runs under the lock.
TEST(Observers, CanBeCalledFromAllUserCode) {
    std::atomic<int> calls{0};
    crew::Pool* pointer = nullptr;
    const auto call = [&] {
        pointer->queued();
        pointer->running();
        pointer->take_exception();
        ++calls;
    };
    struct Watcher {
        std::function<void()> action;
        explicit Watcher(std::function<void()> a) : action(std::move(a)) {}
        Watcher(const Watcher& other) : action(other.action) { action(); }
        Watcher& operator=(const Watcher&) = delete;
        ~Watcher() { action(); }
    };
    crew::Options settings = options(1, 4);
    settings.on_exception = [&](const std::exception_ptr&) { call(); };
    crew::Pool pool(settings);
    pointer = &pool;
    const Watcher watcher(call); // calls the pool when it is copied and when it is destroyed

    pool.post([watcher, call] { call(); });
    EXPECT_TRUE(pool.try_post(crew::followed_by([watcher] {}, [watcher, call](const crew::Outcome<void>&) { call(); })));
    pool.post([watcher] { throw 1; });
    struct LoudError {
        std::shared_ptr<Watcher> watcher;
    };
    pool.wait_idle();
    // Exceptions that are dropped because one is kept already.
    settings.on_exception = nullptr;
    {
        crew::Pool other(settings);
        for (int i = 0; i < 3; ++i) other.post([&] { throw LoudError{std::make_shared<Watcher>(call)}; });
        other.wait_idle();
    }
    // Jobs that are discarded.
    Hold hold(pool);
    pool.post([watcher] {});
    std::thread discarding([&] { EXPECT_EQ(pool.discard(), 1u); });
    wait_until([&] { return pool.queued() == 0; });
    hold.release();
    discarding.join();
    EXPECT_GT(calls, 10);
}
