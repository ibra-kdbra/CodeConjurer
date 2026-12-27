#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "regauto/symbol_set.hpp"

namespace regauto {

using ClassId = std::uint32_t;

/// A set of symbols that is split into classes. An automaton treats all symbols of a class alike, so the size of an
/// automaton depends on what an expression distinguishes and not on the million code points of Unicode.
///
/// Classes are numbered by their smallest symbol, are never empty, and together hold every symbol of the alphabet
/// exactly once.
class Alphabet {
public:
    /// The coarsest split in which each of the sets `told_apart` is a union of classes (as far as it lies inside
    /// `symbols`). Throws Error (empty_alphabet) if there is no symbol at all.
    explicit Alphabet(SymbolSet symbols, const std::vector<SymbolSet>& told_apart = {});

    const SymbolSet& symbols() const noexcept { return symbols_; }
    std::size_t size() const noexcept { return classes_.size(); }
    const SymbolSet& operator[](ClassId id) const { return classes_[id]; }

    /// The class of a symbol, or nothing if the symbol is not in the alphabet.
    std::optional<ClassId> find(char32_t symbol) const noexcept;

    /// The classes inside `set`, which has to be a union of classes, as ranges [first, last) of class numbers.
    std::vector<std::pair<ClassId, ClassId>> classes_of(const SymbolSet& set) const;

    /// Joins classes: `group_of[i]` names the group of class i.
    Alphabet merged(const std::vector<std::uint32_t>& group_of) const;

    /// A member of the class to show to people: the first printable one, or the smallest if none is printable.
    char32_t representative(ClassId id) const;

    /// Short name of a class: the symbols, or "any other" / "any" for the class that holds the bulk of a large
    /// alphabet.
    std::string label(ClassId id) const;

    friend bool operator==(const Alphabet& a, const Alphabet& b) {
        return a.symbols_ == b.symbols_ && a.classes_ == b.classes_;
    }
    friend bool operator!=(const Alphabet& a, const Alphabet& b) { return !(a == b); }

private:
    struct Segment {
        SymbolRange range;
        ClassId id;
    };

    Alphabet() = default;
    void index();

    SymbolSet symbols_;
    std::vector<SymbolSet> classes_;
    std::vector<Segment> segments_;           // all ranges of all classes in ascending order
    std::array<std::uint32_t, 128> ascii_{}; // class + 1, or 0; saves the search for the usual symbols
    std::optional<ClassId> bulk_;             // the class that is called "any other"
};

} // namespace regauto
