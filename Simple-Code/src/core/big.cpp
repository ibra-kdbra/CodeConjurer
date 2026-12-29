#include "core/big.hpp"

namespace algo {

Big::Big(std::int64_t value) : negative_(value < 0) {
    std::uint64_t amount = static_cast<std::uint64_t>(value);
    if (negative_) amount = ~amount + 1;
    for (; amount != 0; amount /= kBase) groups_.push_back(static_cast<std::uint32_t>(amount % kBase));
}

bool Big::parse(const std::string& text, Big& result) {
    std::size_t begin = 0;
    const bool negative = !text.empty() && text[0] == '-';
    if (!text.empty() && (text[0] == '-' || text[0] == '+')) begin = 1;
    if (begin == text.size()) return false;
    for (std::size_t i = begin; i < text.size(); ++i)
        if (text[i] < '0' || text[i] > '9') return false;

    result.groups_.clear();
    result.groups_.reserve((text.size() - begin) / 9 + 1);
    for (std::size_t end = text.size(); end > begin;) {
        const std::size_t from = end - begin > 9 ? end - 9 : begin;
        std::uint32_t group = 0;
        for (std::size_t i = from; i < end; ++i) group = group * 10 + static_cast<std::uint32_t>(text[i] - '0');
        result.groups_.push_back(group);
        end = from;
    }
    result.negative_ = negative;
    result.trim();
    return true;
}

Big Big::fromBinary(std::vector<std::uint64_t> groups) {
    Big result;
    while (!groups.empty()) {
        // One division by 10^9 of the whole number, 32 bits at a time.
        std::uint64_t rest = 0;
        for (std::size_t i = groups.size(); i-- > 0;) {
            const std::uint64_t upper = (rest << 32) | (groups[i] >> 32);
            rest = upper % kBase;
            const std::uint64_t lower = (rest << 32) | (groups[i] & 0xFFFFFFFFu);
            rest = lower % kBase;
            groups[i] = ((upper / kBase) << 32) | (lower / kBase);
        }
        result.groups_.push_back(static_cast<std::uint32_t>(rest));
        while (!groups.empty() && groups.back() == 0) groups.pop_back();
    }
    result.trim();
    return result;
}

void Big::trim() {
    while (!groups_.empty() && groups_.back() == 0) groups_.pop_back();
    if (groups_.empty()) negative_ = false;
}

int Big::compareAmounts(const Big& a, const Big& b) {
    if (a.groups_.size() != b.groups_.size()) return a.groups_.size() < b.groups_.size() ? -1 : 1;
    for (std::size_t i = a.groups_.size(); i-- > 0;)
        if (a.groups_[i] != b.groups_[i]) return a.groups_[i] < b.groups_[i] ? -1 : 1;
    return 0;
}

int Big::compare(const Big& other) const {
    if (negative_ != other.negative_) return negative_ ? -1 : 1;
    const int amounts = compareAmounts(*this, other);
    return negative_ ? -amounts : amounts;
}

void Big::addAmount(const Big& other) {
    const std::size_t otherSize = other.groups_.size(); // other may be *this
    if (groups_.size() < otherSize) groups_.resize(otherSize, 0);
    std::uint32_t carry = 0;
    for (std::size_t i = 0; i < groups_.size() && (i < otherSize || carry != 0); ++i) {
        std::uint32_t sum = groups_[i] + carry + (i < otherSize ? other.groups_[i] : 0);
        carry = sum >= kBase ? 1 : 0;
        groups_[i] = carry != 0 ? sum - kBase : sum;
    }
    if (carry != 0) groups_.push_back(carry);
}

void Big::subtractSmallerAmount(const Big& other) {
    std::uint32_t borrow = 0;
    for (std::size_t i = 0; i < groups_.size() && (i < other.groups_.size() || borrow != 0); ++i) {
        const std::uint32_t take = borrow + (i < other.groups_.size() ? other.groups_[i] : 0);
        borrow = groups_[i] < take ? 1 : 0;
        groups_[i] = groups_[i] + (borrow != 0 ? kBase : 0) - take;
    }
    trim();
}

Big Big::operator-() const {
    Big result = *this;
    result.negative_ = !negative_ && !isZero();
    return result;
}

Big& Big::operator+=(const Big& other) {
    if (negative_ == other.negative_ || other.isZero()) {
        addAmount(other);
    } else if (compareAmounts(*this, other) >= 0) {
        subtractSmallerAmount(other);
    } else {
        Big result = other;
        result.subtractSmallerAmount(*this);
        *this = std::move(result);
    }
    return *this;
}

Big& Big::operator-=(const Big& other) { return *this += -other; }

Big& Big::multiplyBy(std::uint32_t factor) {
    std::uint64_t carry = 0;
    for (std::uint32_t& group : groups_) {
        const std::uint64_t product = std::uint64_t{group} * factor + carry;
        group = static_cast<std::uint32_t>(product % kBase);
        carry = product / kBase;
    }
    for (; carry != 0; carry /= kBase) groups_.push_back(static_cast<std::uint32_t>(carry % kBase));
    trim();
    return *this;
}

std::uint32_t Big::divideBy(std::uint32_t divisor) {
    std::uint64_t rest = 0;
    for (std::size_t i = groups_.size(); i-- > 0;) {
        const std::uint64_t current = rest * kBase + groups_[i];
        groups_[i] = static_cast<std::uint32_t>(current / divisor);
        rest = current % divisor;
    }
    trim();
    return static_cast<std::uint32_t>(rest);
}

std::string Big::toString() const {
    if (isZero()) return "0";
    std::string text = negative_ ? "-" : "";
    text.reserve(text.size() + groups_.size() * 9);
    text += std::to_string(groups_.back());
    for (std::size_t i = groups_.size() - 1; i-- > 0;) {
        std::uint32_t group = groups_[i];
        const std::size_t end = text.size() + 9;
        text.resize(end, '0');
        for (std::size_t at = end; group != 0; group /= 10) text[--at] = static_cast<char>('0' + group % 10);
    }
    return text;
}

} // namespace algo
