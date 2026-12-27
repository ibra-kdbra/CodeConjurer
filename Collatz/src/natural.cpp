#include "hailstone/natural.hpp"

#include <algorithm>
#include <utility>

#include "hailstone/decimal_value.hpp"
#include "wide.hpp"

namespace hailstone {

using detail::high_word;
using detail::low_word;
using detail::u128;

namespace {

constexpr std::size_t digits_per_word = 19;  // 10^19 is the largest power of ten below 2^64

[[noreturn]] void bad_digit(const char* expected) {
    throw Error(ErrorKind::not_a_number, std::string("expected only ") + expected);
}

}  // namespace

void Natural::trim() noexcept {
    while (!words_.empty() && words_.back() == 0) words_.pop_back();
}

Natural Natural::from_words(std::vector<Word> least_significant_first) {
    Natural result;
    result.words_ = std::move(least_significant_first);
    result.trim();
    return result;
}

Natural Natural::from_decimal(std::string_view digits) {
    if (digits.empty()) bad_digit("decimal digits, got an empty text");
    Natural result;
    result.words_.reserve(digits.size() / digits_per_word + 1);
    // The first group takes the odd digits, so that all others are full.
    std::size_t take = (digits.size() - 1) % digits_per_word + 1;
    while (!digits.empty()) {
        Word group = 0;
        Word scale = 1;
        for (const char c : digits.substr(0, take)) {
            if (c < '0' || c > '9') bad_digit("decimal digits");
            group = group * 10 + static_cast<Word>(c - '0');
            scale *= 10;
        }
        result.multiply_by(scale);
        result.add_word(group);
        digits.remove_prefix(take);
        take = digits_per_word;
    }
    return result;
}

Natural Natural::from_hex(std::string_view digits) {
    if (digits.empty()) bad_digit("hexadecimal digits, got an empty text");
    Natural result;
    result.words_.assign((digits.size() + 15) / 16, 0);
    std::size_t position = 0;  // counted from the least significant digit
    for (auto it = digits.rbegin(); it != digits.rend(); ++it, ++position) {
        const char c = *it;
        Word digit = 0;
        if (c >= '0' && c <= '9') digit = static_cast<Word>(c - '0');
        else if (c >= 'a' && c <= 'f') digit = static_cast<Word>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = static_cast<Word>(c - 'A' + 10);
        else bad_digit("hexadecimal digits");
        result.words_[position / 16] |= digit << (4 * (position % 16));
    }
    result.trim();
    return result;
}

Natural Natural::power(const Natural& base, std::uint64_t exponent) {
    if (exponent == 0) return 1;
    if (base <= 1) return base.is_zero() ? Natural() : Natural(1);
    if (base.words_.size() == 1 && (base.words_[0] & (base.words_[0] - 1)) == 0) {
        const auto bits = static_cast<std::uint64_t>(__builtin_ctzll(base.words_[0]));
        if (exponent > UINT64_MAX / bits) throw Error(ErrorKind::too_long, "the power is too large");
        return Natural(1) << (bits * exponent);
    }
    Natural result = 1;
    if (base.words_.size() == 1) {
        // Collect as many factors as fit into one word and multiply by that.
        const Word factor = base.words_[0];
        Word packed = factor;
        std::uint64_t in_packed = 1;
        while (packed <= UINT64_MAX / factor) {
            packed *= factor;
            ++in_packed;
        }
        for (; exponent >= in_packed; exponent -= in_packed) result.multiply_by(packed);
        for (; exponent > 0; --exponent) result.multiply_by(factor);
        return result;
    }
    for (Natural square = base;;) {
        if (exponent & 1) result = result * square;
        exponent >>= 1;
        if (exponent == 0) return result;
        square = square * square;
    }
}

std::string Natural::to_decimal() const { return DecimalValue(*this).to_string(); }

std::string Natural::to_hex() const {
    if (words_.empty()) return "0";
    static const char digits[] = "0123456789abcdef";
    std::string text;
    text.reserve(words_.size() * 16);
    bool leading = true;
    for (auto word = words_.rbegin(); word != words_.rend(); ++word) {
        for (int shift = 60; shift >= 0; shift -= 4) {
            const Word digit = (*word >> shift) & 15;
            if (leading && digit == 0) continue;
            leading = false;
            text += digits[digit];
        }
    }
    return text;
}

std::uint64_t Natural::bit_length() const noexcept {
    if (words_.empty()) return 0;
    return (words_.size() - 1) * 64 + detail::bit_length(words_.back());
}

std::uint64_t Natural::decimal_length() const {
    if (words_.empty()) return 1;
    const std::uint64_t least = detail::min_digits(bit_length());
    const std::uint64_t most = detail::max_digits(bit_length());
    if (least == most) return least;
    return *this < power(10, least) ? least : most;
}

std::optional<std::uint64_t> Natural::to_u64() const noexcept {
    if (words_.size() > 1) return std::nullopt;
    return words_.empty() ? 0 : words_[0];
}

int Natural::compare(const Natural& other) const noexcept {
    if (words_.size() != other.words_.size()) return words_.size() < other.words_.size() ? -1 : 1;
    for (std::size_t i = words_.size(); i-- > 0;) {
        if (words_[i] != other.words_[i]) return words_[i] < other.words_[i] ? -1 : 1;
    }
    return 0;
}

int Natural::compare_word(Word other) const noexcept {
    if (words_.size() > 1) return 1;
    const Word mine = words_.empty() ? 0 : words_[0];
    return mine == other ? 0 : (mine < other ? -1 : 1);
}

Natural& Natural::operator+=(const Natural& other) {
    const std::size_t count = other.words_.size();  // taken first: `other` may be *this
    if (words_.size() < count) words_.resize(count, 0);
    Word carry = 0;
    for (std::size_t i = 0; i < words_.size() && (i < count || carry != 0); ++i) {
        const u128 sum = u128{words_[i]} + (i < count ? other.words_[i] : 0) + carry;
        words_[i] = low_word(sum);
        carry = high_word(sum);
    }
    if (carry != 0) words_.push_back(carry);
    return *this;
}

Natural& Natural::operator-=(const Natural& other) {
    if (compare(other) < 0) throw Error(ErrorKind::arithmetic, "the difference of two natural numbers is negative");
    const std::size_t count = other.words_.size();
    Word borrow = 0;
    for (std::size_t i = 0; i < words_.size() && (i < count || borrow != 0); ++i) {
        const u128 difference = u128{words_[i]} - (i < count ? other.words_[i] : 0) - borrow;
        words_[i] = low_word(difference);
        borrow = high_word(difference) != 0 ? 1 : 0;
    }
    trim();
    return *this;
}

Natural& Natural::multiply_by(Word factor) {
    if (factor == 0) {
        words_.clear();
        return *this;
    }
    Word carry = 0;
    for (Word& word : words_) {
        const u128 product = u128{word} * factor + carry;
        word = low_word(product);
        carry = high_word(product);
    }
    if (carry != 0) words_.push_back(carry);
    return *this;
}

Natural& Natural::add_word(Word addend) {
    for (Word& word : words_) {
        word += addend;
        if (word >= addend) return *this;
        addend = 1;
    }
    if (addend != 0) words_.push_back(addend);
    return *this;
}

Natural::Word Natural::divide_by(Word divisor) {
    if (divisor == 0) throw Error(ErrorKind::arithmetic, "division by zero");
    if (words_.empty()) return 0;
    const detail::WordDivider divider(divisor);
    const unsigned shift = divider.shift();
    Word remainder = shift == 0 ? 0 : words_.back() >> (64 - shift);
    for (std::size_t i = words_.size(); i-- > 0;) {
        Word low = words_[i] << shift;
        if (shift != 0 && i > 0) low |= words_[i - 1] >> (64 - shift);
        words_[i] = divider.divide(remainder, low);
    }
    trim();
    return remainder >> shift;
}

Natural& Natural::operator<<=(std::uint64_t bits) {
    if (words_.empty() || bits == 0) return *this;
    const auto whole = static_cast<std::size_t>(bits / 64);
    const auto part = static_cast<unsigned>(bits % 64);
    if (part != 0) {
        Word carry = 0;
        for (Word& word : words_) {
            const Word next = word >> (64 - part);
            word = (word << part) | carry;
            carry = next;
        }
        if (carry != 0) words_.push_back(carry);
    }
    words_.insert(words_.begin(), whole, 0);
    return *this;
}

Natural& Natural::operator>>=(std::uint64_t bits) {
    if (bits / 64 >= words_.size()) {
        words_.clear();
        return *this;
    }
    words_.erase(words_.begin(), words_.begin() + static_cast<std::ptrdiff_t>(bits / 64));
    const auto part = static_cast<unsigned>(bits % 64);
    if (part != 0) assign_shifted_product(*this, part, 1, 0);
    return *this;
}

void Natural::assign_shifted_product(const Natural& source, unsigned shift, Word factor, Word addend) {
    const std::size_t count = source.words_.size();
    if (this != &source) words_.resize(count);
    Word carry = addend;
    // Word i + 1 of the source is read before word i of the result is written, which allows aliasing.
    for (std::size_t i = 0; i < count; ++i) {
        Word word = source.words_[i] >> shift;
        if (shift != 0 && i + 1 < count) word |= source.words_[i + 1] << (64 - shift);
        const u128 product = u128{word} * factor + carry;
        words_[i] = low_word(product);
        carry = high_word(product);
    }
    if (carry != 0) words_.push_back(carry);
    trim();
}

Natural operator*(const Natural& a, const Natural& b) {
    if (a.is_zero() || b.is_zero()) return {};
    Natural result;
    result.words_.assign(a.words_.size() + b.words_.size(), 0);
    for (std::size_t i = 0; i < a.words_.size(); ++i) {
        Natural::Word carry = 0;
        for (std::size_t j = 0; j < b.words_.size(); ++j) {
            const u128 sum = u128{a.words_[i]} * b.words_[j] + result.words_[i + j] + carry;
            result.words_[i + j] = low_word(sum);
            carry = high_word(sum);
        }
        result.words_[i + b.words_.size()] = carry;
    }
    result.trim();
    return result;
}

}  // namespace hailstone
