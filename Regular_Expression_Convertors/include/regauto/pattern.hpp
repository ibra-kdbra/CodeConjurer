#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "regauto/limits.hpp"
#include "regauto/symbol_set.hpp"

namespace regauto {

enum class Syntax {
    standard, ///< | * + ? {m,n} classes and escapes; the dot is any symbol
    textbook, ///< union | or +, concatenation by juxtaposition or dot, star; $ or ε is the empty word
};

struct ParseOptions {
    Syntax syntax = Syntax::standard;
    SymbolSet alphabet = SymbolSet::all();
    Limits limits = {};
};

/// A parsed regular expression. An object of this class is always a well-formed expression.
///
/// The tree is stored as an array in which children come before their parents, so that it can be walked and freed
/// without recursion whatever its depth is.
class Pattern {
public:
    enum class Kind {
        empty_word,
        symbols,       ///< one symbol out of sets()[set]
        concatenation, ///< two or more children
        alternation,   ///< two or more children
        repetition,    ///< one child, between `min` and `max` times
    };

    static constexpr std::uint32_t unlimited = 0xFFFFFFFF;
    static constexpr std::uint32_t none = 0xFFFFFFFF;

    struct Node {
        Kind kind = Kind::empty_word;
        std::uint32_t set = none;
        std::uint32_t min = 0;
        std::uint32_t max = 0;
        std::uint32_t first_child = none;
        std::uint32_t next_sibling = none;
    };

    /// Throws Error with the position of the problem.
    explicit Pattern(std::string_view text, const ParseOptions& options = {});

    const std::string& text() const noexcept { return text_; }
    Syntax syntax() const noexcept { return syntax_; }
    const SymbolSet& alphabet() const noexcept { return alphabet_; }

    const std::vector<Node>& nodes() const noexcept { return nodes_; }
    const Node& root() const { return nodes_.back(); }
    /// The distinct symbol sets that nodes refer to. A set can be empty, for example [^p] over the alphabet p.
    const std::vector<SymbolSet>& sets() const noexcept { return sets_; }

private:
    std::string text_;
    Syntax syntax_;
    SymbolSet alphabet_;
    std::vector<Node> nodes_;
    std::vector<SymbolSet> sets_;
};

} // namespace regauto
