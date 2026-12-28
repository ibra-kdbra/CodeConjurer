#include "behavioral/lessons.hpp"
#include "behavioral/observer.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <functional>
#include <limits>
#include <random>
#include <type_traits>

namespace {

using namespace patterns::observer;
using support::contains;
using support::message_of;

// Two shelves with one list of listeners would mix up their news.
static_assert(!std::is_copy_constructible_v<Shelf> && !std::is_move_constructible_v<Shelf>);
static_assert(!std::is_copy_assignable_v<Shelf> && !std::is_move_assignable_v<Shelf>);

/// Remembers the changes it was told of and does something each time.
class Probe : public Listener {
public:
    explicit Probe(std::function<void()> action = {}) : action_(std::move(action)) {}
    std::vector<long long> heard;
    void booked(const Booking& booking) override {
        heard.push_back(booking.change);
        if (action_) action_();
    }

private:
    std::function<void()> action_;
};

using Heard = std::vector<long long>;

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "observer"});
    return support::run({patterns::behavioral_lessons()}, arguments);
}

TEST(ObserverTest, SceneOfTheReadme) {
    const std::string expected =
        "stock 7\nstock 3\norder 17, fewer than 5 are left\nstock 23\nstock 18\n4 bookings: 12 sold, 20 delivered\n";
    EXPECT_EQ(run({}).out, expected);
    EXPECT_EQ(run({"--stock", "10", "--book", "-3,-4,+20,-5", "--minimum", "5", "--full", "20"}).out, expected);
}

TEST(ObserverTest, TheBuyerOrdersOnceForEachDelivery) {
    // Two sales while the order is on its way lead to no second order.
    EXPECT_EQ(
        run({"--book", "-6,-1,-1,+16"}).out,
        "stock 4\norder 16, fewer than 5 are left\nstock 3\nstock 2\nstock 18\n4 bookings: 8 sold, 16 delivered\n");
    // A delivery that is too small is followed by the next order at once.
    EXPECT_EQ(run({"--book", "-9,+1"}).out,
              "stock 1\norder 19, fewer than 5 are left\nstock 2\norder 18, fewer than 5 are left\n"
              "2 bookings: 9 sold, 1 delivered\n");
    // Exactly the minimum is enough, and a delivery nobody waits for does not matter.
    EXPECT_EQ(run({"--book", "-5,1"}).out, "stock 5\nstock 6\n2 bookings: 5 sold, 1 delivered\n");
    EXPECT_EQ(run({"--minimum", "0", "--full", "0", "--book", "-10"}).out,
              "stock 0\n1 booking: 10 sold, 0 delivered\n");
}

TEST(ObserverTest, MoreIsNotSoldThanThereIs) {
    const auto result = run({"--book", "-3,-8,-1"});
    EXPECT_EQ(result.status, 1);
    EXPECT_EQ(result.out, "stock 7\n");  // nobody has heard of the second booking
    EXPECT_EQ(result.err, "patterns: only 7 pieces on the shelf; a booking of -8 is not possible\n");
}

TEST(ObserverTest, RefusedBookingsChangeNothing) {
    constexpr long long largest = std::numeric_limits<long long>::max();
    Shelf shelf(5);
    Probe probe;
    shelf.log_on(probe);
    for (const long long wrong : {0LL, -6LL, largest - 4, std::numeric_limits<long long>::min()}) {
        EXPECT_THROW(shelf.book(wrong), std::invalid_argument) << wrong;
    }
    EXPECT_EQ(shelf.stock(), 5);
    EXPECT_EQ(probe.heard, Heard());
    shelf.book(largest - 5);
    shelf.book(-largest);
    EXPECT_EQ(shelf.stock(), 0);
    EXPECT_THROW(Shelf(-1), std::invalid_argument);
    std::ostringstream out;
    EXPECT_THROW(Buyer(shelf, 5, 4, out), std::invalid_argument);
    EXPECT_THROW(Buyer(shelf, -1, 4, out), std::invalid_argument);
}

TEST(ObserverTest, WrongOptions) {
    EXPECT_EQ(run({"--book", ""}).out, "0 bookings: 0 sold, 0 delivered\n");
    for (const char* wrong : {",", "-3,", "0", "-0", "+0", "x", "-3;4", "+-3", "+", "-", "++3", "1000001", "-1000001",
                              " 3", "99999999999999999999"}) {
        const auto result = run({"--book", wrong});
        EXPECT_EQ(result.status, 2) << wrong;
        EXPECT_TRUE(contains(result.err, "option --book")) << result.err;
        EXPECT_EQ(result.out, "") << wrong;
    }
    EXPECT_EQ(run({"--book", "1000000,-1000000"}).status, 0);
    EXPECT_EQ(run({"--stock", "-1"}).status, 2);
    EXPECT_EQ(run({"--minimum", "21"}).status, 2);
    EXPECT_EQ(run({"--minimum", "20"}).status, 0);
}

TEST(ObserverTest, LoggingOnTwiceCountsOnce) {
    Shelf shelf(10);
    Probe probe;
    EXPECT_TRUE(shelf.log_on(probe));
    EXPECT_FALSE(shelf.log_on(probe));
    shelf.book(-1);
    EXPECT_EQ(probe.heard, Heard{-1});
    EXPECT_TRUE(shelf.log_off(probe));
    EXPECT_FALSE(shelf.log_off(probe));
    shelf.book(-2);
    EXPECT_EQ(probe.heard, Heard{-1});
    EXPECT_TRUE(shelf.log_on(probe));
    shelf.book(-3);
    EXPECT_EQ(probe.heard, (Heard{-1, -3}));
}

TEST(ObserverTest, LoggingOffDuringTheNews) {
    Shelf shelf(10);
    Probe before;
    Probe once([&] { shelf.log_off(once); });
    Probe after;
    Probe last;
    for (Probe* probe : {&before, &once, &after, &last}) shelf.log_on(*probe);
    shelf.book(-1);
    shelf.book(-2);
    EXPECT_EQ(once.heard, Heard{-1});
    for (const Probe* probe : {&before, &after, &last}) EXPECT_EQ(probe->heard, (Heard{-1, -2}));
}

TEST(ObserverTest, LoggingOthersOffDuringTheNews) {
    Shelf shelf(10);
    Probe earlier;
    Probe later;
    Probe last;
    Probe strict([&] {
        shelf.log_off(earlier);
        shelf.log_off(later);
    });
    for (Probe* probe : {&earlier, &strict, &later, &last}) shelf.log_on(*probe);
    shelf.book(-1);
    EXPECT_EQ(earlier.heard, Heard{-1});
    EXPECT_EQ(later.heard, Heard());  // was logged off before its turn
    EXPECT_EQ(last.heard, Heard{-1});
}

TEST(ObserverTest, LoggingOnDuringTheNews) {
    Shelf shelf(10);
    Probe newcomer;
    Probe host([&] { shelf.log_on(newcomer); });
    Probe last;
    shelf.log_on(host);
    shelf.log_on(last);
    shelf.book(-1);
    EXPECT_EQ(newcomer.heard, Heard());
    shelf.book(-2);
    EXPECT_EQ(newcomer.heard, Heard{-2});
    EXPECT_EQ(last.heard, (Heard{-1, -2}));
}

TEST(ObserverTest, WhoLogsOffAndOnAgainHearsOfTheNextBooking) {
    Shelf shelf(10);
    Probe restless([&] {
        shelf.log_off(restless);
        shelf.log_on(restless);
    });
    Probe other;
    shelf.log_on(restless);
    shelf.log_on(other);
    for (const long long change : {-1, -2, -3}) shelf.book(change);
    EXPECT_EQ(restless.heard, (Heard{-1, -2, -3}));
    EXPECT_EQ(other.heard, (Heard{-1, -2, -3}));
}

TEST(ObserverTest, EitherSideMayGoFirst) {
    Probe survivor;
    {
        Shelf shelf(10);
        shelf.log_on(survivor);
        {
            Probe short_lived;
            shelf.log_on(short_lived);
        }
        shelf.book(-1);
    }
    Shelf one(10);
    Shelf two(10);
    one.log_on(survivor);  // may go on with other shelves, also with two of them
    two.log_on(survivor);
    one.book(-2);
    two.book(-3);
    one.log_off(survivor);
    one.book(-4);
    two.book(-5);
    EXPECT_EQ(survivor.heard, (Heard{-1, -2, -3, -5}));
}

TEST(ObserverTest, DestructionDuringTheNews) {
    auto shelf = std::make_unique<Shelf>(10);
    auto victim = std::make_unique<Probe>();
    Probe destroyer([&] {
        victim.reset();
        shelf.reset();
    });
    Probe last;
    shelf->log_on(destroyer);
    shelf->log_on(*victim);
    shelf->log_on(last);
    shelf->book(-1);
    EXPECT_EQ(last.heard, Heard{-1});  // the news reaches everybody who is still there
}

TEST(ObserverTest, ExceptionsDoNotStopTheNews) {
    Shelf shelf(10);
    Probe first([] { throw std::runtime_error("one"); });
    Probe second([] { throw std::runtime_error("two"); });
    Probe last;
    for (Probe* probe : {&first, &second, &last}) shelf.log_on(*probe);
    EXPECT_EQ(message_of<std::runtime_error>([&] { shelf.book(-1); }), "one");
    EXPECT_EQ(second.heard, Heard{-1});
    EXPECT_EQ(last.heard, Heard{-1});
    EXPECT_EQ(shelf.stock(), 9);
    shelf.log_off(first);
    EXPECT_EQ(message_of<std::runtime_error>([&] { shelf.book(-1); }), "two");  // the shelf can be used as before
}

TEST(ObserverTest, AListenerMustNotBook) {
    Shelf shelf(10);
    Probe greedy([&] { shelf.book(-1); });
    Probe last;
    shelf.log_on(greedy);
    shelf.log_on(last);
    EXPECT_THROW(shelf.book(-2), std::logic_error);
    EXPECT_EQ(shelf.stock(), 8);
    EXPECT_EQ(last.heard, Heard{-2});
    shelf.log_off(greedy);
    shelf.book(-3);
    EXPECT_EQ(shelf.stock(), 5);
}

/// The scene against the same rules without any observers.
TEST(ObserverTest, RandomBookings) {
    std::mt19937 random(21);
    for (int round = 0; round < 200; ++round) {
        long long stock = random() % 50;
        const long long minimum = random() % 20;
        const long long full = minimum + random() % 30;
        std::vector<std::string> arguments = {"--stock", std::to_string(stock), "--minimum", std::to_string(minimum),
                                              "--full",  std::to_string(full),  "--book"};
        std::string book;
        std::string expected;
        long long sold = 0;
        long long delivered = 0;
        std::size_t count = 0;
        bool ordered = false;
        for (int i = 0; i < 30; ++i) {
            const long long change = static_cast<long long>(random() % 41) - 25;
            if (change == 0 || stock + change < 0) continue;
            book += (book.empty() ? "" : ",") + std::to_string(change);
            ++count;
            stock += change;
            (change < 0 ? sold : delivered) += std::abs(change);
            if (change > 0) ordered = false;
            expected += "stock " + std::to_string(stock) + '\n';
            if (stock < minimum && !ordered) {
                expected +=
                    "order " + std::to_string(full - stock) + ", fewer than " + std::to_string(minimum) + " are left\n";
                ordered = true;
            }
        }
        expected += std::to_string(count) + (count == 1 ? " booking: " : " bookings: ") + std::to_string(sold) +
                    " sold, " + std::to_string(delivered) + " delivered\n";
        arguments.push_back(book);
        EXPECT_EQ(run(arguments).out, expected) << book;
    }
}

}  // namespace
