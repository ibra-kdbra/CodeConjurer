#include <atomic>
#include <set>
#include <system_error>

#include "support.hpp"

TEST(Construction, ThePoolIsReadyAtOnce) {
    crew::Pool pool(3);
    EXPECT_EQ(pool.thread_count(), 3u);
    EXPECT_EQ(pool.submit([] { return 1; }).get(), 1);
}

TEST(Construction, AutomaticMeansOneThreadPerHardwareThread) {
    const std::size_t expected = std::max(std::thread::hardware_concurrency(), 1u);
    EXPECT_EQ(crew::Pool().thread_count(), expected);
    EXPECT_EQ(crew::Pool(crew::automatic).thread_count(), expected);
    EXPECT_EQ(crew::Pool(crew::Options()).thread_count(), expected);
}

TEST(Construction, SenselessNumbersAreRefused) {
    EXPECT_THROW(crew::Pool(0), std::invalid_argument);
    EXPECT_THROW(crew::Pool(-3), std::invalid_argument);
    EXPECT_THROW(crew::Pool(-1LL), std::invalid_argument);
    EXPECT_THROW(crew::Pool(0u), std::invalid_argument);
    EXPECT_THROW(crew::Pool(static_cast<std::size_t>(-1)), std::invalid_argument);
    EXPECT_THROW(crew::Pool(crew::Pool::most_threads + 1), std::invalid_argument);
    EXPECT_THROW(options(2, 0), std::invalid_argument); // capacity
    EXPECT_THROW(options(2, -5), std::invalid_argument);
    EXPECT_EQ(message_of<std::invalid_argument>([] { crew::Pool pool(-3); }), "a number from 1 is needed, not -3");
    // Other types than integers do not even compile.
    static_assert(!std::is_constructible_v<crew::Pool, double>);
    static_assert(!std::is_constructible_v<crew::Pool, bool>);
}

TEST(Construction, APoolStaysWhereItIs) {
    static_assert(!std::is_copy_constructible_v<crew::Pool> && !std::is_move_constructible_v<crew::Pool>);
    static_assert(!std::is_copy_assignable_v<crew::Pool> && !std::is_move_assignable_v<crew::Pool>);
}

TEST(Construction, StartHookRunsOnEveryThreadBeforeAnyJob) {
    std::mutex mutex;
    std::set<std::size_t> numbers;
    std::set<std::thread::id> threads;
    crew::Options settings = options(4);
    settings.on_thread_start = [&](std::size_t number) {
        const std::lock_guard lock(mutex);
        numbers.insert(number);
        threads.insert(std::this_thread::get_id());
    };
    crew::Pool pool(settings);
    // No lock is needed: the constructor returns after the last call.
    EXPECT_EQ(numbers, (std::set<std::size_t>{0, 1, 2, 3}));
    EXPECT_EQ(threads.size(), 4u);
    EXPECT_EQ(threads.count(pool.submit([] { return std::this_thread::get_id(); }).get()), 1u);
}

TEST(Construction, FailsIfTheStartHookFails) {
    std::atomic<int> calls{0};
    crew::Options settings = options(4);
    settings.on_thread_start = [&](std::size_t number) {
        ++calls;
        if (number == 2) throw std::runtime_error("no name for thread 2");
    };
    EXPECT_EQ(message_of<std::runtime_error>([&] { crew::Pool pool(settings); }), "no name for thread 2");
    EXPECT_EQ(calls, 4); // and all of them were joined
}

// The system refuses a thread: simulated with the option that starts threads.
TEST(Construction, EndsTheOtherThreadsIfOneIsRefused) {
    for (int refused = 0; refused < 5; ++refused)
        for (const bool with_hook : {false, true}) {
            std::atomic<int> alive{0};
            int started = 0;
            const auto watcher = std::make_shared<int>(0);
            crew::Options settings = options(5);
            if (with_hook) settings.on_thread_start = [watcher](std::size_t) { std::this_thread::yield(); };
            settings.start_thread = [&, watcher](std::function<void()> body) {
                if (started == refused)
                    throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
                ++started;
                ++alive;
                return std::thread([&alive, body = std::move(body)] {
                    body();
                    --alive;
                });
            };
            EXPECT_THROW(crew::Pool pool(settings), std::system_error);
            EXPECT_EQ(started, refused);
            EXPECT_EQ(alive, 0);
            settings = {};
            EXPECT_EQ(watcher.use_count(), 1);
        }
}

TEST(Construction, StartThreadHasToReturnAThread) {
    crew::Options settings = options(2);
    settings.start_thread = [](const std::function<void()>&) { return std::thread(); };
    EXPECT_THROW(crew::Pool pool(settings), std::invalid_argument);
}

TEST(Construction, StartThreadIsUsedForEveryThread) {
    int started = 0;
    crew::Options settings = options(3);
    settings.start_thread = [&](std::function<void()> body) {
        ++started;
        return std::thread(std::move(body));
    };
    crew::Pool pool(settings);
    EXPECT_EQ(started, 3);
    EXPECT_EQ(pool.submit([] { return 5; }).get(), 5);
}
