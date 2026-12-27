#include "hailstone/decimal_value.hpp"

#include <array>

#include "wide.hpp"

namespace hailstone {

namespace {

constexpr std::uint64_t group_base = 1'000'000'000'000'000'000U;  // 10^18, so three times a group still fits
constexpr std::size_t digits_per_group = 18;

struct DigitPairs {
    char text[200];
    constexpr DigitPairs() : text() {
        for (int i = 0; i < 100; ++i) {
            text[2 * i] = static_cast<char>('0' + i / 10);
            text[2 * i + 1] = static_cast<char>('0' + i % 10);
        }
    }
};
constexpr DigitPairs digit_pairs;

void write_six(std::uint32_t value, char* out) {
    for (int pair = 2; pair >= 0; --pair) {
        const std::uint32_t rest = value / 100;
        const char* digits = digit_pairs.text + 2 * (value - rest * 100);
        out[2 * pair] = digits[0];
        out[2 * pair + 1] = digits[1];
        value = rest;
    }
}

void write_group(std::uint64_t group, char* out) {
    const std::uint64_t upper = group / 1'000'000;
    write_six(static_cast<std::uint32_t>(group - upper * 1'000'000), out + 12);
    const std::uint64_t top = upper / 1'000'000;
    write_six(static_cast<std::uint32_t>(upper - top * 1'000'000), out + 6);
    write_six(static_cast<std::uint32_t>(top), out);
}

std::size_t digits_of(std::uint64_t value) {
    std::size_t count = 1;
    while (value >= 10) {
        value /= 10;
        ++count;
    }
    return count;
}

}  // namespace

DecimalValue::DecimalValue(const Natural& value) {
    Natural rest = value;
    groups_.reserve(static_cast<std::size_t>(rest.bit_length() / 59 + 2));
    while (!rest.is_zero()) groups_.push_back(rest.divide_by(group_base));
    if (groups_.empty()) groups_.push_back(0);
}

std::size_t DecimalValue::digit_count() const noexcept {
    return (groups_.size() - 1) * digits_per_group + digits_of(groups_.back());
}

void DecimalValue::triple_and_add_one() {
    std::uint64_t carry = 1;
    for (std::uint64_t& group : groups_) {
        std::uint64_t value = 3 * group + carry;
        carry = 0;
        // The quotient is 0, 1 or 2; two conditional subtractions are cheaper than a division.
        if (value >= group_base) {
            value -= group_base;
            ++carry;
        }
        if (value >= group_base) {
            value -= group_base;
            ++carry;
        }
        group = value;
    }
    if (carry != 0) groups_.push_back(carry);
}

void DecimalValue::halve() noexcept {
    std::uint64_t from_above = 0;
    for (std::size_t i = groups_.size(); i-- > 0;) {
        const std::uint64_t group = groups_[i];
        groups_[i] = group / 2 + from_above;
        from_above = (group & 1) * (group_base / 2);
    }
    if (groups_.size() > 1 && groups_.back() == 0) groups_.pop_back();
}

int DecimalValue::compare(const DecimalValue& other) const noexcept {
    if (groups_.size() != other.groups_.size()) return groups_.size() < other.groups_.size() ? -1 : 1;
    for (std::size_t i = groups_.size(); i-- > 0;) {
        if (groups_[i] != other.groups_[i]) return groups_[i] < other.groups_[i] ? -1 : 1;
    }
    return 0;
}

char* DecimalValue::write(char* out) const noexcept {
    std::uint64_t top = groups_.back();
    const std::size_t top_digits = digits_of(top);
    for (std::size_t i = top_digits; i-- > 0;) {
        out[i] = static_cast<char>('0' + top % 10);
        top /= 10;
    }
    out += top_digits;
    for (std::size_t i = groups_.size() - 1; i-- > 0;) {
        write_group(groups_[i], out);
        out += digits_per_group;
    }
    return out;
}

std::string DecimalValue::to_string() const {
    std::string text(digit_count(), '0');
    write(text.data());
    return text;
}

Natural DecimalValue::to_natural() const {
    Natural result;
    for (std::size_t i = groups_.size(); i-- > 0;) {
        result.multiply_by(group_base);
        result.add_word(groups_[i]);
    }
    return result;
}

}  // namespace hailstone
