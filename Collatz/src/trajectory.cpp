#include "hailstone/trajectory.hpp"

#include <algorithm>

#include "wide.hpp"

namespace hailstone {

using detail::high_word;
using detail::low_word;
using detail::u128;

const char* status_name(Status status) noexcept {
    switch (status) {
        case Status::complete: return "complete";
        case Status::step_limit: return "step_limit";
        case Status::digit_limit: return "digit_limit";
        case Status::interrupted: return "interrupted";
    }
    return "";
}

const char* rule_name(Rule rule) noexcept { return rule == Rule::standard ? "standard" : "shortcut"; }

namespace {

const Natural& checked(const Natural& start, const Limits& limits) {
    if (start.is_zero()) throw Error(ErrorKind::not_positive, "a sequence cannot start at zero");
    if (limits.max_digits != 0 && detail::max_digits(start.bit_length()) > limits.max_digits &&
        start.decimal_length() > limits.max_digits)
        throw Error(ErrorKind::too_long,
                    "the start has more than " + std::to_string(limits.max_digits) + " decimal digits, the limit");
    return start;
}

bool stop_requested(const Limits& limits) {
    return limits.stop != nullptr && limits.stop->load(std::memory_order_relaxed);
}

}  // namespace

Walker::Walker(const Natural& start, Rule rule, const Limits& limits)
    : rule_(rule), limits_(limits), start_(checked(start, limits)), value_(start_), first_(value_), peak_(value_) {}

bool Walker::advance() {
    if (value_.is_one() || status_ != Status::complete) return false;
    if (stop_requested(limits_)) {
        status_ = Status::interrupted;
        return false;
    }
    if (limits_.max_steps != 0 && index() >= limits_.max_steps) {
        status_ = Status::step_limit;
        return false;
    }
    if (value_.is_even()) {
        value_.halve();
        ++even_steps_;
    } else {
        const auto grow = [this](DecimalValue& value) {
            value.triple_and_add_one();
            if (rule_ == Rule::shortcut) value.halve();
        };
        if (limits_.max_digits != 0 && value_.digit_count() >= limits_.max_digits) {
            // Only here can the next value be too long. It is tried on a copy, so that value() stays the last one seen.
            DecimalValue next = value_;
            grow(next);
            if (next.digit_count() > limits_.max_digits) {
                status_ = Status::digit_limit;
                return false;
            }
            value_ = std::move(next);
        } else {
            grow(value_);
        }
        ++odd_steps_;
        if (value_.compare(peak_) > 0) {
            peak_ = value_;
            peak_index_ = index();
        }
    }
    if (!stopping_time_ && value_.compare(first_) < 0) stopping_time_ = index();
    return true;
}

Summary Walker::summary() const {
    Summary result;
    result.start = start_;
    result.status = status_;
    result.steps = index();
    result.odd_steps = odd_steps_;
    result.even_steps = even_steps_;
    result.peak = peak_.to_natural();
    result.peak_index = peak_index_;
    result.stopping_time = stopping_time_;
    return result;
}

namespace {

// Number of halvings that one block of the long path covers.
//
// Write a value as n = a * 2^block + b with b < 2^block. While fewer than `block` halvings have been made, every
// later value has the form a * m + c, where m is still even, so its parity is that of c and the path of n is the
// path of b. A tripling maps (m, c) to (3m, 3c + 1), a halving to (m/2, c/2). Hence
//     m <= 2 * 3^block        (reached when all steps are odd ones), and
//     c <  m * b / 2^block + m / 2 < 1.5 * m,
// because c = m * b / 2^block + r with r < m / 2. For block = 39 this gives m < 2^63 and c < 2^64.
constexpr unsigned block = 39;

constexpr u128 widest = ~u128{0};

Natural to_natural(u128 value) { return Natural::from_words({low_word(value), high_word(value)}); }

class Summarizer {
public:
    Summarizer(const Natural& start, Rule rule, const Limits& limits)
        : rule_(rule), limits_(limits), value_(checked(start, limits)), peak_(start) {
        result_.start = start;
        max_steps_ = limits.max_steps == 0 ? UINT64_MAX : limits.max_steps;
        if (limits.max_digits != 0 && limits.max_digits <= 38) {
            digit_bound_ = 1;
            for (std::uint64_t i = 0; i < limits.max_digits; ++i) digit_bound_ *= 10;
            --digit_bound_;
        }
    }

    Summary run() {
        bool going = true;
        while (going && !value_.is_one()) {
            const std::size_t words = value_.words().size();
            if (words >= 3) going = run_long();
            else going = words == 2 ? run_machine<u128>() : run_machine<std::uint64_t>();
        }
        result_.steps = result_.odd_steps + result_.even_steps;
        result_.peak = std::move(peak_);
        return std::move(result_);
    }

private:
    std::uint64_t steps() const { return result_.odd_steps + result_.even_steps; }

    bool stop(Status status) {
        result_.status = status;
        return false;
    }

    // Steps with machine integers until 1 is reached, a limit stops the run, or the value leaves the type.
    template <class Word>
    bool run_machine() {
        constexpr Word largest = ~Word{0};
        const auto narrow = [](const Natural& number) {
            const auto& words = number.words();
            if constexpr (sizeof(Word) == 8) return words.size() > 1 ? largest : words[0];
            else return words.size() > 2 ? largest : (words.size() == 2 ? u128{words[1]} << 64 : 0) | words[0];
        };
        Word value = narrow(value_);
        // A start or peak that does not fit is larger than every value seen here, and so is the substitute.
        const Word start = narrow(result_.start);
        Word peak = narrow(peak_);
        const Word digit_bound = digit_bound_ > largest ? largest : static_cast<Word>(digit_bound_);
        std::uint64_t odd = result_.odd_steps;
        std::uint64_t even = result_.even_steps;
        std::uint64_t peak_index = result_.peak_index;
        std::uint64_t stopped_at = 0;
        bool below = result_.stopping_time.has_value();
        bool grown = false;
        bool widen = false;
        Status status = Status::complete;

        // The wide type gives way to the narrow one well below 2^64, so that a value near the border does not go to and
        // fro. Every value is compared with start and peak before that happens.
        const Word lowest = sizeof(Word) == 8 ? Word{1} : static_cast<Word>(u128{1} << 60);
        while (value > lowest) {
            if (odd + even >= max_steps_) {
                status = Status::step_limit;
                break;
            }
            if ((value & 1) == 0) {
                value >>= 1;
                ++even;
            } else {
                if (value > (largest - 1) / 3) {
                    widen = true;
                    break;
                }
                Word next = 3 * value + 1;
                if (rule_ == Rule::shortcut) next >>= 1;
                if (next > digit_bound) {
                    status = Status::digit_limit;
                    break;
                }
                value = next;
                ++odd;
                if (value > peak) {
                    peak = value;
                    peak_index = odd + even;
                    grown = true;
                }
                if (((odd & 0xfff) == 0) && stop_requested(limits_)) {
                    status = Status::interrupted;
                    break;
                }
            }
            if (!below && value < start) {
                below = true;
                stopped_at = odd + even;
            }
        }

        value_ = to_natural(value);
        result_.odd_steps = odd;
        result_.even_steps = even;
        if (grown) {
            peak_ = to_natural(peak);
            result_.peak_index = peak_index;
        }
        if (below && !result_.stopping_time) result_.stopping_time = stopped_at;
        if (status != Status::complete) return stop(status);
        return widen ? step_once() : true;
    }

    bool run_long() {
        while (value_.words().size() >= 3) {
            if (stop_requested(limits_)) return stop(Status::interrupted);
            if (!step_block() && !step_through_block()) return false;
        }
        return true;
    }

    // One step in full precision, with all checks.
    bool step_once() {
        if (value_.is_one()) return true;
        if (steps() >= max_steps_) return stop(Status::step_limit);
        if (value_.is_even()) {
            value_ >>= 1;
            ++result_.even_steps;
        } else {
            Natural next;
            next.assign_shifted_product(value_, 0, 3, 1);
            if (rule_ == Rule::shortcut) next >>= 1;
            if (too_long(next)) return stop(Status::digit_limit);
            value_ = std::move(next);
            ++result_.odd_steps;
            if (value_ > peak_) {
                peak_ = value_;
                result_.peak_index = steps();
            }
        }
        if (!result_.stopping_time && value_ < result_.start) result_.stopping_time = steps();
        return true;
    }

    bool step_through_block() {
        for (unsigned i = 0; i < 2 * block; ++i) {
            if (!step_once()) return false;
        }
        return true;
    }

    // Moves the value over `block` halvings at once. Returns false, without any change, when something happens
    // inside of the block that has to be located exactly: a limit, or the first value below the start.
    bool step_block() {
        std::uint64_t m = std::uint64_t{1} << block;
        std::uint64_t c = value_.words()[0] & (m - 1);
        std::uint64_t odd = 0;
        std::uint64_t even = 0;
        std::uint64_t top_m = 0;
        std::uint64_t top_c = 0;
        std::uint64_t top_steps = 0;
        std::uint64_t bottom_m = UINT64_MAX;
        // The value has at least 129 bits, so a >= 2^89 outweighs every c: of two values in the block the one with the
        // larger m is the larger one. No two of them share the same m, since each step changes the powers of 2 and 3.
        const auto visit = [&] {
            if (m > top_m) {
                top_m = m;
                top_c = c;
                top_steps = odd + even;
            }
            bottom_m = std::min(bottom_m, m);
        };
        for (unsigned halvings = 0; halvings < block; ++halvings) {
            if (c & 1) {
                m *= 3;
                c = 3 * c + 1;
                ++odd;
                if (rule_ == Rule::standard) {
                    visit();
                    ++even;
                }
            } else {
                ++even;
            }
            m >>= 1;
            c >>= 1;
            visit();
        }
        const std::uint64_t used = steps();
        if (max_steps_ - used < odd + even) return false;

        const std::uint64_t a_bits = value_.bit_length() - block;
        // a * bottom_m has at least a_bits + bits(bottom_m) - 1 bits.
        if (!result_.stopping_time && a_bits + detail::bit_length(bottom_m) - 1 <= result_.start.bit_length())
            return false;
        // a * top_m + top_c < (a + 1.5) * top_m has at most one bit more than the sum of the lengths.
        if (a_bits + detail::bit_length(top_m) + 1 >= peak_.bit_length()) {
            candidate_.assign_shifted_product(value_, block, top_m, top_c);
            if (candidate_ > peak_) {
                if (too_long(candidate_)) return false;
                std::swap(peak_, candidate_);
                result_.peak_index = used + top_steps;
            }
        }
        value_.assign_shifted_product(value_, block, m, c);
        result_.odd_steps += odd;
        result_.even_steps += even;
        return true;
    }

    bool too_long(const Natural& number) {
        if (limits_.max_digits == 0 || detail::max_digits(number.bit_length()) <= limits_.max_digits) return false;
        if (first_too_long_.is_zero()) first_too_long_ = Natural::power(10, limits_.max_digits);
        return number >= first_too_long_;
    }

    Rule rule_;
    Limits limits_;
    Summary result_;
    Natural value_;
    Natural peak_;
    Natural candidate_;
    Natural first_too_long_;  // 10^max_digits, computed when a value comes near to it
    std::uint64_t max_steps_ = 0;
    u128 digit_bound_ = widest;  // largest machine integer within the digit limit
};

}  // namespace

Summary summarize(const Natural& start, Rule rule, const Limits& limits) {
    return Summarizer(start, rule, limits).run();
}

}  // namespace hailstone
