#include <patternkit/shared_store.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {

using patternkit::ConcurrentSharedStore;
using patternkit::SharedStore;

struct ForOne {
    using Store = SharedStore<std::string>;
};
struct ForMany {
    using Store = ConcurrentSharedStore<std::string>;
};
template <class T>
class SharedStoreTest : public testing::Test {};
using Variants = testing::Types<ForOne, ForMany>;
TYPED_TEST_SUITE(SharedStoreTest, Variants, );  // Clang warns if the last argument is missing

TYPED_TEST(SharedStoreTest, EqualValuesShareOneObject) {
    typename TypeParam::Store store;
    const auto a = store.get("one");
    const auto b = store.get("two");
    const auto c = store.get(std::string("o") + "ne");
    EXPECT_EQ(a, c);
    EXPECT_NE(a, b);
    EXPECT_EQ(*a, "one");
    EXPECT_EQ(store.size(), 2U);
    EXPECT_EQ(store.requests(), 3U);
    EXPECT_EQ(store.created(), 2U);
}

TYPED_TEST(SharedStoreTest, UnusedObjectsAreReleased) {
    typename TypeParam::Store store;
    auto a = store.get("one");
    auto b = store.get("one");
    a.reset();
    EXPECT_EQ(store.size(), 1U);
    b.reset();
    EXPECT_EQ(store.size(), 0U);
    EXPECT_EQ(*store.get("one"), "one");  // released at the end of this line
    EXPECT_EQ(store.size(), 0U);
    EXPECT_EQ(store.created(), 2U);
}

TYPED_TEST(SharedStoreTest, HandlesOutliveTheStore) {
    std::shared_ptr<const std::string> handle;
    {
        typename TypeParam::Store store;
        handle = store.get("still here");
    }
    EXPECT_EQ(*handle, "still here");
}

struct Fussy {
    int number;
    static bool fail;
    explicit Fussy(int number_) : number(number_) {}
    Fussy(const Fussy& other) : number(other.number) {
        if (fail) throw std::runtime_error("cannot be copied now");
    }
};
bool Fussy::fail = false;
struct FussyHash {
    std::size_t operator()(const Fussy&) const { return 1; }  // everything collides
};
struct FussyEqual {
    bool operator()(const Fussy& a, const Fussy& b) const { return a.number == b.number; }
};

TEST(SharedStore, OwnRulesAndFailures) {
    SharedStore<Fussy, FussyHash, FussyEqual> store;
    const Fussy five(5);
    Fussy::fail = true;
    EXPECT_THROW(store.get(five), std::runtime_error);
    EXPECT_EQ(store.size(), 0U);
    EXPECT_EQ(store.requests(), 0U);
    Fussy::fail = false;
    const auto a = store.get(five);
    const auto b = store.get(Fussy(6));
    Fussy::fail = true;
    EXPECT_EQ(store.get(five), a);  // no copy is needed for a value that exists
    EXPECT_NE(a, b);
    EXPECT_EQ(store.size(), 2U);
    Fussy::fail = false;
}

TEST(SharedStore, RandomUseAgreesWithASet) {
    std::mt19937 random(10);
    SharedStore<int> store;
    std::vector<std::shared_ptr<const int>> handles;
    for (int step = 0; step < 5000; ++step) {
        if (handles.empty() || random() % 2 == 0) {
            handles.push_back(store.get(static_cast<int>(random() % 50)));
        } else {
            std::swap(handles[random() % handles.size()], handles.back());
            handles.pop_back();
        }
        std::set<int> values;
        std::set<const int*> objects;
        for (const auto& handle : handles) {
            values.insert(*handle);
            objects.insert(handle.get());
        }
        ASSERT_EQ(store.size(), values.size());
        ASSERT_EQ(objects.size(), values.size());
    }
}

TEST(ConcurrentSharedStore, SeveralThreadsTakeAndRelease) {
    ConcurrentSharedStore<int> store;
    std::atomic<int> wrong{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&store, &wrong, t] {
            std::mt19937 random(static_cast<unsigned>(t));
            for (int i = 0; i < 20'000; ++i) {
                // Few values, so that the last handle often goes away while another thread asks for the same value.
                const int value = static_cast<int>(random() % 3);
                const auto a = store.get(value);
                const auto b = store.get(value);
                if (a != b || *a != value) ++wrong;
            }
        });
    }
    for (std::thread& thread : threads) thread.join();
    EXPECT_EQ(wrong, 0);
    EXPECT_EQ(store.size(), 0U);
    EXPECT_EQ(store.requests(), 4 * 20'000 * 2U);
}

}  // namespace
