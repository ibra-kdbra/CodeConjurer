#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace regauto {

struct SymbolRange {
    char32_t first;
    char32_t last; ///< inclusive

    friend bool operator==(SymbolRange a, SymbolRange b) { return a.first == b.first && a.last == b.last; }
    friend bool operator!=(SymbolRange a, SymbolRange b) { return !(a == b); }
    friend bool operator<(SymbolRange a, SymbolRange b) {
        return a.first != b.first ? a.first < b.first : a.last < b.last;
    }
};

/// A set of Unicode code points, kept as sorted ranges that neither touch nor overlap. Surrogates are never members
/// because they cannot occur in a text.
class SymbolSet {
public:
    SymbolSet() = default;
    explicit SymbolSet(char32_t symbol);
    /// Ranges in any order, overlapping or not. A range whose end lies before its start adds nothing.
    explicit SymbolSet(std::vector<SymbolRange> ranges);

    /// Every code point that can occur in a text.
    static SymbolSet all();

    /// Reads a set such as `a-z0-9_`: the notation of the inside of a character class, where only `-` and `\` are
    /// special. Throws Error.
    static SymbolSet parse(std::string_view text);

    bool empty() const noexcept { return ranges_.empty(); }
    std::size_t size() const noexcept;
    bool contains(char32_t symbol) const noexcept;
    bool contains(const SymbolSet& other) const;
    const std::vector<SymbolRange>& ranges() const noexcept { return ranges_; }
    /// The smallest member. The set must not be empty.
    char32_t smallest() const { return ranges_.front().first; }

    friend SymbolSet operator|(const SymbolSet& a, const SymbolSet& b);
    friend SymbolSet operator&(const SymbolSet& a, const SymbolSet& b);
    friend SymbolSet operator-(const SymbolSet& a, const SymbolSet& b);
    friend bool operator==(const SymbolSet& a, const SymbolSet& b) { return a.ranges_ == b.ranges_; }
    friend bool operator!=(const SymbolSet& a, const SymbolSet& b) { return !(a == b); }
    friend bool operator<(const SymbolSet& a, const SymbolSet& b) { return a.ranges_ < b.ranges_; }

private:
    std::vector<SymbolRange> ranges_;
};

/// One symbol as it is, several in brackets such as [a-cx]. White space and unprintable symbols are escaped, and the
/// letter ε is written \ε so that it cannot be taken for the empty word.
std::string to_string(const SymbolSet& set);

} // namespace regauto
