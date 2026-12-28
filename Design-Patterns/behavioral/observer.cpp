#include "observer.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <limits>
#include <ostream>
#include <stdexcept>

namespace patterns::observer {

Listener::~Listener() {
    for (const auto& contact : contacts_) {
        if (const auto alive = contact.lock()) alive->listener = nullptr;
    }
}

Shelf::Shelf(long long stock) : stock_(stock) {
    if (stock < 0) throw std::invalid_argument("a shelf cannot have fewer than 0 pieces");
}

bool Shelf::log_on(Listener& listener) {
    // A good moment to throw away what has ended on the other side.
    contacts_.erase(std::remove_if(contacts_.begin(), contacts_.end(),
                                   [](const auto& contact) { return contact->listener == nullptr; }),
                    contacts_.end());
    auto& others = listener.contacts_;
    others.erase(std::remove_if(others.begin(), others.end(), [](const auto& contact) { return contact.expired(); }),
                 others.end());

    const auto is_this_one = [&listener](const auto& contact) { return contact->listener == &listener; };
    if (std::any_of(contacts_.begin(), contacts_.end(), is_this_one)) return false;
    const auto contact = std::make_shared<Listener::Contact>(Listener::Contact{&listener});
    others.push_back(contact);  // first the side that does no harm if the other one fails
    contacts_.push_back(contact);
    return true;
}

bool Shelf::log_off(Listener& listener) {
    const auto contact = std::find_if(contacts_.begin(), contacts_.end(),
                                      [&listener](const auto& candidate) { return candidate->listener == &listener; });
    if (contact == contacts_.end()) return false;
    (*contact)->listener = nullptr;  // book() may have a copy of the list in its hands
    contacts_.erase(contact);
    return true;
}

void Shelf::book(long long change) {
    if (*telling_) throw std::logic_error("whoever is told of a booking must not make another one");
    if (change == 0) throw std::invalid_argument("a booking of 0 pieces changes nothing");
    if (change < -stock_) {
        throw std::invalid_argument("only " + text::counted(static_cast<std::size_t>(stock_), "piece") +
                                    " on the shelf; a booking of " + std::to_string(change) + " is not possible");
    }
    if (change > std::numeric_limits<long long>::max() - stock_) {
        throw std::invalid_argument("the stock would become too large");
    }

    // Logging on and off changes the list of the shelf but not this copy of it, so nobody is left out or told twice.
    const auto everybody = contacts_;
    const auto telling = telling_;
    stock_ += change;
    const Booking booking{change, stock_};

    // From here on nothing of this object is used: a listener may even destroy the shelf.
    std::exception_ptr first_error;
    *telling = true;
    for (std::size_t i = 0; i < everybody.size(); ++i) {
        Listener* const listener = everybody[i]->listener;
        if (listener == nullptr) continue;  // has logged off in the meantime
        try {
            const trace::Step step("the shelf tells listener ", i + 1, " of ", everybody.size(), " about ", change);
            listener->booked(booking);
        } catch (...) {
            if (!first_error) first_error = std::current_exception();
        }
    }
    *telling = false;
    if (first_error) std::rethrow_exception(first_error);
}

void Display::booked(const Booking& booking) { out_ << "stock " << booking.stock << '\n'; }

Buyer::Buyer(Shelf& shelf, long long minimum, long long full, std::ostream& out)
    : shelf_(shelf), minimum_(minimum), full_(full), out_(out) {
    if (minimum < 0 || full < minimum) throw std::invalid_argument("a full shelf must have at least the minimum");
    shelf_.log_on(*this);
}

void Buyer::booked(const Booking& booking) {
    if (booking.stock >= minimum_) return;
    out_ << "order " << full_ - booking.stock << ", fewer than " << minimum_ << " are left\n";
    trace::say("the buyer logs off until the delivery comes");
    shelf_.log_off(*this);
}

void Buyer::delivery_arrived() {
    if (shelf_.log_on(*this)) trace::say("the buyer logs on again");
}

void Ledger::booked(const Booking& booking) {
    ++bookings_;
    (booking.change < 0 ? sold_ : delivered_) += std::abs(booking.change);
    trace::say("the ledger notes booking ", bookings_);
}

std::string Ledger::summary() const {
    return text::counted(bookings_, "booking") + ": " + std::to_string(sold_) + " sold, " + std::to_string(delivered_) +
           " delivered";
}

namespace {

constexpr long long most_pieces = 1'000'000;

/// "-3,+20": what leaves the shelf and what arrives. A delivery may be written without its sign.
std::vector<long long> read_bookings(const std::string& list) {
    std::vector<long long> result;
    if (list.empty()) return result;
    for (const std::string& part : text::split(list, ',')) {
        const bool plus = part.size() > 1 && part[0] == '+' && part[1] != '-';
        const auto pieces = text::whole_number(plus ? part.substr(1) : part);
        if (!pieces || *pieces == 0 || *pieces < -most_pieces || *pieces > most_pieces) {
            throw UsageError("option --book: " + text::quoted(part) +
                             " is no sale such as -3 and no delivery such as +20, each of 1 to " +
                             std::to_string(most_pieces) + " pieces");
        }
        result.push_back(*pieces);
    }
    return result;
}

}  // namespace

std::vector<Option> options() {
    const Limits limits{0, most_pieces};
    return {Option::number("stock", "pieces on the shelf at the start", limits).with_default("10"),
            Option::text("book", "LIST", "sales and deliveries, one after another").with_default("-3,-4,+20,-5"),
            Option::number("minimum", "with fewer pieces the buyer orders", limits).with_default("5"),
            Option::number("full", "so many there should be after an order", limits).with_default("20")};
}

void run(const Options& options, Console& console) {
    const std::vector<long long> bookings = read_bookings(options.text("book"));
    const long long minimum = options.number("minimum");
    const long long full = options.number("full");
    if (full < minimum) throw UsageError("option --full must not be smaller than --minimum");

    Shelf shelf(options.number("stock"));
    Display display(console.out);
    Ledger ledger;
    shelf.log_on(display);
    shelf.log_on(ledger);
    Buyer buyer(shelf, minimum, full, console.out);
    for (const long long change : bookings) {
        if (change > 0) buyer.delivery_arrived();
        shelf.book(change);
    }
    console.out << ledger.summary() << '\n';
}

}  // namespace patterns::observer
