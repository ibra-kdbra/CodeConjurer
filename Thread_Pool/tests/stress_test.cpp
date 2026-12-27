#include <atomic>
#include <random>

#include "support.hpp"

using namespace std::chrono_literals;

// Several threads do everything at once, and somebody ends the pool at a random moment. Every accepted job has to run
// or to be discarded exactly once, and nothing may hang.
TEST(Stress, MixedOperationsAndShutdownAtAnyMoment) {
    for (unsigned seed = 0; seed < 150; ++seed) {
        std::mt19937 random(seed);
        crew::Options settings;
        settings.threads = 1 + random() % 6;
        if (random() % 2 == 0) settings.capacity = 1 + random() % 10;
        std::atomic<int> handled{0};
        settings.on_exception = [&](const std::exception_ptr&) { ++handled; };
        std::atomic<int> accepted{0};
        std::atomic<int> ran{0};
        std::atomic<int> thrown{0};
        const auto captured = std::make_shared<int>(0);
        std::size_t discarded = 0;
        {
            crew::Pool pool(settings);
            std::vector<std::thread> threads;
            for (int t = 0; t < 4; ++t)
                threads.emplace_back([&, state = random()]() mutable {
                    std::mt19937 choice(static_cast<unsigned>(state));
                    try {
                        for (int i = 0; i < 300; ++i) {
                            const auto job = [&, captured] { ++ran; };
                            switch (choice() % 8) {
                            case 0: pool.post(job), ++accepted; break;
                            case 1: accepted += pool.try_post(job) ? 1 : 0; break;
                            case 2: accepted += pool.post_for(std::chrono::microseconds(50), job) ? 1 : 0; break;
                            case 3: {
                                auto future = pool.submit(job);
                                ++accepted;
                                if (choice() % 4 == 0) {
                                    try {
                                        future.get();
                                    } catch (const crew::JobDiscarded&) {
                                    }
                                }
                                break;
                            }
                            case 4:
                                pool.post([&, captured] {
                                    ++ran;
                                    ++thrown;
                                    throw std::runtime_error("on purpose");
                                });
                                ++accepted;
                                break;
                            case 5: {
                                std::atomic<int> visited{0};
                                pool.parallel_for(0, 40, [&](int) { ++visited; }, 3);
                                EXPECT_EQ(visited, 40);
                                break;
                            }
                            case 6:
                                pool.post([&, captured] {
                                    ++ran;
                                    try {
                                        auto inner = pool.submit([&, captured] { return ++ran; });
                                        ++accepted;
                                        pool.await(inner);
                                    } catch (const crew::PoolClosed&) {
                                    } catch (const crew::JobDiscarded&) {
                                    }
                                });
                                ++accepted;
                                break;
                            default: (void)pool.wait_idle_for(std::chrono::microseconds(20)); break;
                            }
                        }
                    } catch (const crew::PoolClosed&) {
                    }
                });
            std::this_thread::sleep_for(std::chrono::microseconds(random() % 3000));
            if (random() % 3 == 0)
                pool.finish();
            else if (random() % 2 == 0)
                discarded = pool.discard();
            for (std::thread& thread : threads) thread.join();
        }
        ASSERT_EQ(ran + static_cast<int>(discarded), accepted) << "seed " << seed;
        ASSERT_EQ(handled, thrown) << "seed " << seed;
        ASSERT_EQ(captured.use_count(), 1) << "seed " << seed;
    }
}
