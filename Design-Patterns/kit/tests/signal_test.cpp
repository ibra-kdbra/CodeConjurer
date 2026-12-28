#include <patternkit/signal.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <map>
#include <random>
#include <string>
#include <thread>
#include <type_traits>

namespace {

using patternkit::ConcurrentSignal;
using patternkit::Connection;
using patternkit::Signal;

static_assert(!std::is_copy_constructible_v<Connection>);
static_assert(std::is_nothrow_move_constructible_v<Connection>);

// The rules for one thread are the same for both kinds, so these tests run with both.
struct ForOne {
    template <class... Args>
    using Type = Signal<Args...>;
};
struct ForMany {
    template <class... Args>
    using Type = ConcurrentSignal<Args...>;
};
template <class T>
class SignalTest : public testing::Test {
public:
    using IntSignal = typename T::template Type<int>;
    using Plain = typename T::template Type<>;
};
using Variants = testing::Types<ForOne, ForMany>;
TYPED_TEST_SUITE(SignalTest, Variants, );  // Clang warns if the last argument is missing

TYPED_TEST(SignalTest, CallsInTheOrderOfConnecting) {
    typename TestFixture::IntSignal signal;
    std::string calls;
    const Connection a = signal.connect([&](int n) { calls += 'a' + std::to_string(n); });
    const Connection b = signal.connect([&](int n) { calls += 'b' + std::to_string(n); });
    signal.emit(1);
    signal.emit(2);
    EXPECT_EQ(calls, "a1b1a2b2");
    EXPECT_EQ(signal.size(), 2U);
    typename TestFixture::Plain nobody;
    nobody.emit();
}

TYPED_TEST(SignalTest, TheConnectionEndsWithItsObject) {
    typename TestFixture::Plain signal;
    int calls = 0;
    {
        Connection connection = signal.connect([&] { ++calls; });
        Connection moved = std::move(connection);
        EXPECT_FALSE(connection.connected());  // NOLINT: a moved connection is defined to be empty
        EXPECT_TRUE(moved.connected());
        signal.emit();
    }
    signal.emit();
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(signal.size(), 0U);

    Connection replaced = signal.connect([&] { ++calls; });
    replaced = signal.connect([&] { calls += 10; });  // ends the first one
    signal.emit();
    EXPECT_EQ(calls, 11);
    replaced.disconnect();
    replaced.disconnect();
    EXPECT_FALSE(replaced.connected());
    signal.connect([&] { calls += 100; }).release();  // stays connected
    signal.emit();
    EXPECT_EQ(calls, 111);
    Connection().disconnect();
}

TYPED_TEST(SignalTest, EitherSideMayGoFirst) {
    auto signal = std::make_unique<typename TestFixture::Plain>();
    Connection connection = signal->connect([] {});
    EXPECT_TRUE(connection.connected());
    signal.reset();
    EXPECT_FALSE(connection.connected());
    connection.disconnect();
}

TYPED_TEST(SignalTest, DisconnectingDuringAMessage) {
    typename TestFixture::Plain signal;
    std::string calls;
    Connection first;
    Connection self;
    Connection later;
    first = signal.connect([&] { calls += 'f'; });
    self = signal.connect([&] {
        calls += 's';
        first.disconnect();
        self.disconnect();
        later.disconnect();
    });
    later = signal.connect([&] { calls += 'l'; });
    const Connection last = signal.connect([&] { calls += 'z'; });
    signal.emit();
    EXPECT_EQ(calls, "fsz");  // `later` is not called any more, `last` is not missed
    EXPECT_EQ(signal.size(), 1U);
    signal.emit();
    EXPECT_EQ(calls, "fszz");
}

TYPED_TEST(SignalTest, ConnectingDuringAMessage) {
    typename TestFixture::Plain signal;
    std::vector<Connection> added;
    int calls = 0;
    const Connection adder = signal.connect([&] {
        for (int i = 0; i < 10; ++i) added.push_back(signal.connect([&] { ++calls; }));
    });
    signal.emit();
    EXPECT_EQ(calls, 0);
    signal.emit();
    EXPECT_EQ(calls, 10);
}

TYPED_TEST(SignalTest, AFunctionMayEmitAgain) {
    typename TestFixture::IntSignal signal;
    std::string calls;
    Connection once;
    const Connection again = signal.connect([&](int n) {
        calls += std::to_string(n);
        if (n > 0) signal.emit(n - 1);
    });
    once = signal.connect([&](int n) {
        calls += char('a' + n);
        once.disconnect();
    });
    const Connection last = signal.connect([&](int n) { calls += char('x' + n); });
    signal.emit(2);
    EXPECT_EQ(calls, "210axyz");
    EXPECT_EQ(signal.size(), 2U);
}

TYPED_TEST(SignalTest, AFunctionMayDestroyTheSignal) {
    auto signal = std::make_unique<typename TestFixture::Plain>();
    int calls = 0;
    const Connection a = signal->connect([&] { signal.reset(); });
    const Connection b = signal->connect([&] { ++calls; });
    signal->emit();
    EXPECT_EQ(calls, 1);  // the message is delivered to the end
    EXPECT_FALSE(b.connected());
}

TYPED_TEST(SignalTest, ConnectionsEndAlsoAfterTheSignal) {
    // The first function destroys the signal and then the second receiver, whose turn would come next.
    auto signal = std::make_unique<typename TestFixture::Plain>();
    struct Receiver {
        int calls = 0;
        Connection connection;
    };
    auto receiver = std::make_unique<Receiver>();
    bool called = false;
    const Connection killer = signal->connect([&] {
        signal.reset();
        receiver.reset();
    });
    receiver->connection = signal->connect([&called, r = receiver.get()] {
        called = true;
        ++r->calls;
    });
    signal->emit();
    EXPECT_FALSE(called);
    EXPECT_FALSE(killer.connected());
}

TYPED_TEST(SignalTest, ExceptionsDoNotStopTheMessage) {
    typename TestFixture::Plain signal;
    int calls = 0;
    const Connection a = signal.connect([] { throw std::runtime_error("one"); });
    const Connection b = signal.connect([] { throw std::logic_error("two"); });
    const Connection c = signal.connect([&] { ++calls; });
    EXPECT_THROW(signal.emit(), std::runtime_error);
    EXPECT_EQ(calls, 1);
    EXPECT_THROW(static_cast<void>(signal.connect(nullptr)), std::bad_function_call);
}

/// Disconnects others when it is destroyed.
struct Chain {
    Connection next;
};

TYPED_TEST(SignalTest, TheEndOfAFunctionMayDisconnectOthers) {
    typename TestFixture::Plain signal;
    int calls = 0;
    Connection last;
    {
        auto chain = std::make_shared<Chain>();
        chain->next = signal.connect([&] { ++calls; });
        last = signal.connect([chain = std::move(chain)] {});
    }
    const Connection other = signal.connect([&] { calls += 10; });
    last.disconnect();
    EXPECT_EQ(signal.size(), 1U);
    signal.emit();
    EXPECT_EQ(calls, 10);

    // The same if it happens during a message.
    Connection carrier;
    {
        auto chain = std::make_shared<Chain>();
        chain->next = signal.connect([&] { calls += 100; });
        carrier = signal.connect([&carrier, chain = std::move(chain)] { carrier.disconnect(); });
    }
    signal.emit();
    EXPECT_EQ(calls, 120);
    EXPECT_EQ(signal.size(), 1U);
}

struct Counted {
    static int copies;
    Counted() = default;
    Counted(const Counted&) { ++copies; }
};
int Counted::copies = 0;

TYPED_TEST(SignalTest, ArgumentsAreHandedOnWithoutCopies) {
    typename TypeParam::template Type<Counted, std::unique_ptr<int>, int&> signal;
    int sum = 0;
    const auto receive = [&sum](const Counted&, const std::unique_ptr<int>& number, int& counter) {
        sum += *number;
        ++counter;
    };
    const Connection a = signal.connect(receive);
    const Connection b = signal.connect(receive);
    int counter = 0;
    signal.emit(Counted(), std::make_unique<int>(5), counter);
    EXPECT_EQ(sum, 10);
    EXPECT_EQ(counter, 2);
    EXPECT_EQ(Counted::copies, 0);
}

/// Several receivers that do random things during messages, compared with rules that are written as simply as possible.
template <class Kind>
class RandomPlay {
public:
    explicit RandomPlay(unsigned seed) : random_(seed) {}

    void play() {
        for (int message = 0; message < 40; ++message) {
            for (std::size_t i = random_() % 3; i > 0; --i) connect();
            for (std::size_t i = random_() % 2; i > 0; --i) disconnect_any();
            send();
            ASSERT_EQ(calls_, expected_);
            ASSERT_EQ(signal_.size(), active_.size());
        }
    }

private:
    void connect() {
        const int number = next_++;
        connections_[number] = signal_.connect([this, number](int depth) { receive(number, depth); });
        active_.push_back(number);
    }
    void disconnect_any() {
        if (active_.empty()) return;
        const std::size_t place = random_() % active_.size();
        connections_.erase(active_[place]);
        active_.erase(active_.begin() + static_cast<std::ptrdiff_t>(place));
    }
    bool is_active(int number) const { return std::count(active_.begin(), active_.end(), number) != 0; }

    /// The model: everybody who was there at the start gets the message, unless he has left before his turn.
    void send(int depth = 0) {
        const std::vector<int> at_the_start = active_;
        std::size_t next = 0;
        // The model runs along: before each call it says who has to be next.
        turns_.push_back([&] {
            while (next < at_the_start.size() && !is_active(at_the_start[next])) ++next;
            return next < at_the_start.size() ? at_the_start[next++] : -1;
        });
        signal_.emit(depth);
        const int missed = turns_.back()();
        turns_.pop_back();
        if (missed != -1) expected_ += std::to_string(missed) + " was missed";
    }
    void receive(int number, int depth) {
        calls_ += std::to_string(number) + ' ';
        expected_ += std::to_string(turns_.back()()) + ' ';
        for (std::size_t i = random_() % 3; i > 0; --i) {
            switch (random_() % 4) {
                case 0: connect(); break;
                case 1: disconnect_any(); break;
                case 2:
                    if (depth < 2 && random_() % 4 == 0) send(depth + 1);
                    break;
                default: break;
            }
        }
    }

    std::mt19937 random_;
    typename Kind::template Type<int> signal_;
    std::map<int, Connection> connections_;
    std::vector<int> active_;
    std::vector<std::function<int()>> turns_;
    std::string calls_;
    std::string expected_;
    int next_ = 0;
};

TYPED_TEST(SignalTest, RandomConnectionsAgreeWithAModel) {
    for (unsigned seed = 0; seed < 200; ++seed) RandomPlay<TypeParam>(seed).play();
}

TEST(ConcurrentSignalTest, EmittingAndConnectingInSeveralThreads) {
    ConcurrentSignal<int> signal;
    std::atomic<int> received{0};
    std::atomic<int> visitors{0};
    const Connection always = signal.connect([&](int n) { received += n; });
    std::vector<std::thread> threads;
    for (int t = 0; t < 3; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < 3000; ++i) signal.emit(1);
        });
        threads.emplace_back([&] {
            for (int i = 0; i < 1000; ++i) {
                const Connection visitor = signal.connect([&](int) { ++visitors; });
                if (i % 10 == 0) signal.emit(0);
            }
        });
    }
    for (std::thread& thread : threads) thread.join();
    EXPECT_EQ(received, 9000);  // nobody who stays misses a message
    EXPECT_GE(visitors, 300);
    EXPECT_EQ(signal.size(), 1U);
}

TEST(ConcurrentSignalTest, DisconnectWaitsForTheEndOfTheFunction) {
    ConcurrentSignal<> signal;
    std::atomic<bool> inside{false};
    std::atomic<bool> finished{false};
    Connection connection = signal.connect([&] {
        inside = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));  // time for a disconnect() that does not wait
        finished = true;
    });
    std::thread emitter([&] { signal.emit(); });
    while (!inside) std::this_thread::yield();
    connection.disconnect();
    EXPECT_TRUE(finished);
    emitter.join();
}

TEST(ConcurrentSignalTest, AfterDisconnectNobodyIsInsideTheFunction) {
    ConcurrentSignal<> signal;
    std::atomic<bool> stop{false};
    std::thread emitter([&] {
        while (!stop) signal.emit();
    });
    for (int i = 0; i < 2000; ++i) {
        // Destroyed right after the connection. If the function were still running, the sanitizers would report it.
        auto number = std::make_unique<int>(0);
        Connection connection = signal.connect([&number] { ++*number; });
        if (i % 4 == 0) std::this_thread::yield();
        connection.disconnect();
        number.reset();
    }
    stop = true;
    emitter.join();
}

TEST(ConcurrentSignalTest, FunctionsThatDisconnectEachOtherDoNotWaitForEver) {
    for (int round = 0; round < 200; ++round) {
        ConcurrentSignal<> one;
        ConcurrentSignal<> two;
        Connection first;
        Connection second;
        std::atomic<bool> go{false};
        first = one.connect([&] { second.disconnect(); });
        second = two.connect([&] {});
        std::thread other([&] {
            while (!go) std::this_thread::yield();
            two.emit();
        });
        go = true;
        one.emit();
        other.join();
        EXPECT_EQ(two.size(), 0U);
    }
}

}  // namespace
