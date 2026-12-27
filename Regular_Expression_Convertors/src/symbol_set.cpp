#include "regauto/symbol_set.hpp"

#include <algorithm>

#include "regauto/unicode.hpp"

namespace regauto {
namespace {

constexpr char32_t largest_symbol = 0x10FFFF;
constexpr SymbolRange surrogates{0xD800, 0xDFFF};

} // namespace

SymbolSet::SymbolSet(char32_t symbol) : SymbolSet(std::vector<SymbolRange>{{symbol, symbol}}) {}

SymbolSet::SymbolSet(std::vector<SymbolRange> ranges) {
    // Cut the surrogates out first, so that joining neighbours below cannot bridge the gap.
    std::vector<SymbolRange> cut;
    cut.reserve(ranges.size() + 1);
    for (SymbolRange range : ranges) {
        range.last = std::min(range.last, largest_symbol);
        if (range.first > range.last) continue;
        if (range.last < surrogates.first || range.first > surrogates.last) {
            cut.push_back(range);
            continue;
        }
        if (range.first < surrogates.first) cut.push_back({range.first, surrogates.first - 1});
        if (range.last > surrogates.last) cut.push_back({surrogates.last + 1, range.last});
    }
    std::sort(cut.begin(), cut.end());
    for (SymbolRange range : cut) {
        if (!ranges_.empty() && range.first <= ranges_.back().last + 1)
            ranges_.back().last = std::max(ranges_.back().last, range.last);
        else
            ranges_.push_back(range);
    }
}

SymbolSet SymbolSet::all() { return SymbolSet(std::vector<SymbolRange>{{0, largest_symbol}}); }

std::size_t SymbolSet::size() const noexcept {
    std::size_t count = 0;
    for (SymbolRange range : ranges_) count += range.last - range.first + 1;
    return count;
}

bool SymbolSet::contains(char32_t symbol) const noexcept {
    const auto after = std::upper_bound(ranges_.begin(), ranges_.end(), symbol,
                                        [](char32_t value, SymbolRange range) { return value < range.first; });
    return after != ranges_.begin() && symbol <= std::prev(after)->last;
}

bool SymbolSet::contains(const SymbolSet& other) const { return (*this & other) == other; }

SymbolSet operator|(const SymbolSet& a, const SymbolSet& b) {
    std::vector<SymbolRange> ranges = a.ranges_;
    ranges.insert(ranges.end(), b.ranges_.begin(), b.ranges_.end());
    return SymbolSet(std::move(ranges));
}

SymbolSet operator&(const SymbolSet& a, const SymbolSet& b) {
    std::vector<SymbolRange> ranges;
    for (auto left = a.ranges_.begin(), right = b.ranges_.begin();
         left != a.ranges_.end() && right != b.ranges_.end();) {
        const SymbolRange common{std::max(left->first, right->first), std::min(left->last, right->last)};
        if (common.first <= common.last) ranges.push_back(common);
        if (left->last < right->last)
            ++left;
        else
            ++right;
    }
    return SymbolSet(std::move(ranges));
}

SymbolSet operator-(const SymbolSet& a, const SymbolSet& b) {
    std::vector<SymbolRange> gaps;
    char32_t from = 0;
    for (SymbolRange range : b.ranges_) {
        if (range.first > from) gaps.push_back({from, range.first - 1});
        from = range.last + 1;
    }
    if (from <= largest_symbol) gaps.push_back({from, largest_symbol});
    return a & SymbolSet(std::move(gaps));
}

std::string to_string(const SymbolSet& set) {
    const auto spell = [](char32_t symbol, bool in_brackets) {
        const bool special =
            symbol == epsilon_letter ||
            (in_brackets && (symbol == U'[' || symbol == U']' || symbol == U'^' || symbol == U'-' || symbol == U'\\'));
        return (special ? "\\" : "") + escape_symbol(symbol);
    };
    if (set.size() == 1) return spell(set.smallest(), false);

    std::string out = "[";
    for (SymbolRange range : set.ranges()) {
        out += spell(range.first, true);
        if (range.last - range.first >= 2) out += "-";
        if (range.last != range.first) out += spell(range.last, true);
    }
    return out + "]";
}

} // namespace regauto
