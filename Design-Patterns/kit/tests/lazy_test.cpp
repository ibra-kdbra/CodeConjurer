#include <patternkit/lazy.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using patternkit::ConcurrentLazy;
using patternkit::Lazy;

template <class T>
class LazyTest : public testing::Test {};

struct ForOne {
    template <class T>
    using Type = Lazy<T>;
};
struct ForMany {
    template <class T>
    using Type = ConcurrentLazy<T>;
};
using Variants = testing::Types<ForOne, ForMany>;
TYPED_TEST_SUITE(LazyTest, Variants, );  // Clang warns if the last argument is missing

TYPED_TEST(LazyTest, CreatesOnceAtTheFirstUse) {
    int calls = 0;
    typename TypeParam::template Type<std::string> lazy([&calls] {
        ++calls;
        return std::string("value");
    });
    EXPECT_FALSE(lazy.created());
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(*lazy, "value");
    EXPECT_EQ(lazy->size(), 5U);
    lazy.get() += "s";
    const auto& constant = lazy;
    EXPECT_EQ(constant.get(), "values");
    EXPECT_EQ(constant->size(), 6U);
    EXPECT_EQ(calls, 1);
    EXPECT_TRUE(lazy.created());
}

TYPED_TEST(LazyTest, AFailureIsNotStored) {
    int calls = 0;
    const typename TypeParam::template Type<int> lazy([&calls] {
        if (++calls < 3) throw std::runtime_error("not yet");
        return calls;
    });
    EXPECT_THROW(lazy.get(), std::runtime_error);
    EXPECT_FALSE(lazy.created());
    EXPECT_THROW(lazy.get(), std::runtime_error);
    EXPECT_EQ(lazy.get(), 3);
    EXPECT_EQ(lazy.get(), 3);
}

struct Rigid {
    static int alive;
    explicit Rigid(int number_) : number(number_) { ++alive; }
    Rigid(const Rigid&) = delete;
    ~Rigid() { --alive; }
    int number;
};
int Rigid::alive = 0;

TYPED_TEST(LazyTest, ValuesNeedNoCopyAndAreDestroyed) {
    {
        const typename TypeParam::template Type<Rigid> used([] { return Rigid(4); });
        const typename TypeParam::template Type<Rigid> unused([] { return Rigid(5); });
        EXPECT_EQ(used->number, 4);
        EXPECT_EQ(Rigid::alive, 1);
    }
    EXPECT_EQ(Rigid::alive, 0);
}

TYPED_TEST(LazyTest, TheFunctionIsReleasedAfterwards) {
    const auto captured = std::make_shared<int>(1);
    const typename TypeParam::template Type<int> lazy([captured] { return *captured; });
    EXPECT_EQ(captured.use_count(), 2);
    lazy.get();
    EXPECT_EQ(captured.use_count(), 1);
}

TYPED_TEST(LazyTest, AValueThatNeedsItself) {
    typename TypeParam::template Type<int>* self = nullptr;
    bool ask = true;
    typename TypeParam::template Type<int> lazy([&] { return ask ? self->get() : 7; });
    self = &lazy;
    EXPECT_THROW(lazy.get(), std::logic_error);
    ask = false;
    EXPECT_EQ(lazy.get(), 7);
}

TYPED_TEST(LazyTest, AnEmptyFunctionIsRefused) {
    EXPECT_THROW(typename TypeParam::template Type<int>(nullptr), std::invalid_argument);
}

TEST(ConcurrentLazyTest, SeveralThreadsCreateOneValue) {
    for (int round = 0; round < 50; ++round) {
        std::atomic<int> calls{0};
        ConcurrentLazy<std::vector<int>> lazy([&calls]() -> std::vector<int> {
            if (++calls == 1) throw std::runtime_error("the first one fails");
            std::this_thread::yield();
            return {1, 2, 3};
        });
        std::atomic<int> failures{0};
        std::atomic<bool> go{false};
        std::vector<const std::vector<int>*> seen(8, nullptr);
        std::vector<std::thread> threads;
        for (auto& place : seen) {
            threads.emplace_back([&] {
                while (!go) std::this_thread::yield();
                try {
                    place = &lazy.get();
                } catch (const std::runtime_error&) {
                    ++failures;
                }
            });
        }
        go = true;
        for (std::thread& thread : threads) thread.join();
        EXPECT_EQ(calls, 2);
        EXPECT_EQ(failures, 1);
        for (const auto* place : seen) {
            if (place != nullptr) {
                EXPECT_EQ(place, &lazy.get());
                EXPECT_EQ(place->size(), 3U);
            }
        }
    }
}

}  // namespace
