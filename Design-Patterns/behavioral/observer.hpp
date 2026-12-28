#pragma once

#include "common/lesson.hpp"
#include "common/trace.hpp"

#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

/// Observer: the stock of a shelf changes, and whoever wants to know about it is told. The shelf does not know
/// who that is or what it does with the news.
namespace patterns::observer {

/// The news: pieces were sold (negative) or delivered (positive), and what is on the shelf since then.
struct Booking {
    long long change;
    long long stock;
};

/// Role: observer. Logs off by itself at the end of its life. One listener may listen to several shelves.
class Listener {
public:
    Listener() = default;
    virtual ~Listener();
    Listener(const Listener&) = delete;  // the shelves know the address
    Listener& operator=(const Listener&) = delete;

    virtual void booked(const Booking& booking) = 0;

private:
    friend class Shelf;
    /// One log-on. Whoever ends it, the shelf or the listener, sets the pointer to null for the other one.
    struct Contact {
        Listener* listener;
    };
    std::vector<std::weak_ptr<Contact>> contacts_;
};

/// Role: subject. Listeners may log on and off at any time, also while they are being told something.
class Shelf {
public:
    explicit Shelf(long long stock);  ///< throws std::invalid_argument for a negative stock
    Shelf(const Shelf&) = delete;     // whoever listens to one shelf has not asked for news of another one
    Shelf& operator=(const Shelf&) = delete;

    long long stock() const { return stock_; }

    /// Returns false, and changes nothing, if the listener is logged on already. Whoever logs on while
    /// the others are being told of a booking hears of the next one.
    bool log_on(Listener& listener);
    /// Returns false if the listener is not logged on. It is not called any more, not even for the booking
    /// that the others are just being told of.
    bool log_off(Listener& listener);

    /// Changes the stock and tells everybody, in the order of logging on. If listeners throw, the others are told
    /// nevertheless, and the first exception reaches the caller at the end; the booking remains valid.
    /// Throws std::invalid_argument, and tells nobody, if nothing would change, if there are not enough pieces, or if
    /// the stock would become too large. A listener must not book itself (std::logic_error), because the others
    /// would then hear of the two bookings in the wrong order.
    void book(long long change);

private:
    long long stock_;
    std::vector<std::shared_ptr<Listener::Contact>> contacts_;
    std::shared_ptr<bool> telling_ = std::make_shared<bool>(false);
};

/// Role: concrete observer. Shows the new stock.
class Display : public Listener {
public:
    explicit Display(std::ostream& out) : out_(out) {}
    void booked(const Booking& booking) override;

private:
    std::ostream& out_;
    trace::Life life_{"the display"};
};

/// Role: concrete observer. Orders as soon as there are fewer pieces than `minimum`, so that there will be `full`.
/// After that it does not listen until the delivery is there, otherwise it would order once more at the next sale.
class Buyer : public Listener {
public:
    /// Logs itself on. The shelf has to live for as long as the buyer is called.
    Buyer(Shelf& shelf, long long minimum, long long full, std::ostream& out);
    void booked(const Booking& booking) override;
    void delivery_arrived();  ///< listens again, from the booking of this delivery on

private:
    Shelf& shelf_;
    long long minimum_;
    long long full_;
    std::ostream& out_;
    trace::Life life_{"the buyer"};
};

/// Role: concrete observer. Says nothing while the others work, but knows the sums at the end.
class Ledger : public Listener {
public:
    void booked(const Booking& booking) override;
    std::string summary() const;  ///< "4 bookings: 12 sold, 20 delivered"

private:
    std::size_t bookings_ = 0;
    long long sold_ = 0;
    long long delivered_ = 0;
    trace::Life life_{"the ledger"};
};

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::observer
