#pragma once

#include <atomic>
#include <cstdint>
#include <optional>

#include "hailstone/decimal_value.hpp"
#include "hailstone/natural.hpp"
#include "hailstone/number_text.hpp"

namespace hailstone {

// standard: n -> n / 2 or 3n + 1. shortcut: n -> n / 2 or (3n + 1) / 2, both counted as one step.
enum class Rule { standard, shortcut };

enum class Status {
    complete,     // 1 was reached
    step_limit,   // Limits::max_steps steps were made and 1 was not reached
    digit_limit,  // the next value would have more than Limits::max_digits decimal digits
    interrupted   // *Limits::stop became true
};

const char* status_name(Status status) noexcept;  // "complete", "step_limit", "digit_limit", "interrupted"
const char* rule_name(Rule rule) noexcept;        // "standard", "shortcut"

struct Limits {
    std::uint64_t max_steps = 10'000'000;          // 0: no limit
    std::uint64_t max_digits = default_max_digits; // 0: no limit
    const std::atomic<bool>* stop = nullptr;       // optional request to stop, polled during the work
};

// What is known about the sequence of one start. After a limit the figures describe the part that was visited.
struct Summary {
    Natural start;
    Status status = Status::complete;
    std::uint64_t steps = 0;
    std::uint64_t odd_steps = 0;
    std::uint64_t even_steps = 0;
    Natural peak;                                // largest visited value, start included
    std::uint64_t peak_index = 0;                // steps after which the peak appeared first
    std::optional<std::uint64_t> stopping_time;  // steps until the first value below the start
};

// Visits the values of one sequence in order.
//
//     Walker walker(27);
//     do { use(walker.index(), walker.value()); } while (walker.advance());
//     Summary summary = walker.summary();
class Walker {
public:
    // Throws Error when `start` is zero or longer than the digit limit.
    explicit Walker(const Natural& start, Rule rule = Rule::standard, const Limits& limits = {});

    // Moves to the next value. False when there is none: value() is 1, or a limit was reached. status() tells which.
    bool advance();

    const DecimalValue& value() const noexcept { return value_; }
    std::uint64_t index() const noexcept { return odd_steps_ + even_steps_; }
    Status status() const noexcept { return status_; }  // meaningful once advance() has returned false
    Summary summary() const;

private:
    Rule rule_;
    Limits limits_;
    Natural start_;
    DecimalValue value_;
    DecimalValue first_;
    DecimalValue peak_;
    Status status_ = Status::complete;
    std::uint64_t odd_steps_ = 0;
    std::uint64_t even_steps_ = 0;
    std::uint64_t peak_index_ = 0;
    std::optional<std::uint64_t> stopping_time_;
};

// The summary alone, without visiting every value: small values take machine arithmetic, large ones are moved many
// steps at a time. The result equals that of a Walker. Throws like the constructor of Walker.
Summary summarize(const Natural& start, Rule rule = Rule::standard, const Limits& limits = {});

}  // namespace hailstone
