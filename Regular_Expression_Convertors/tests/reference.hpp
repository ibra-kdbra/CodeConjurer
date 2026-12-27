#pragma once

#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "regauto/automaton.hpp"

/// A second implementation of regular languages that shares no code with the library: random expression trees, a text
/// printer for them, and a matcher that follows the definition of the operators literally. Slow and simple on purpose.
namespace reference {

/// The words of the tests consist of these letters. Expressions never mention the last one by name, so it also stands
/// for "any symbol that the expression does not know".
inline const std::u32string letters = U"pqx";

struct Tree;
using TreePtr = std::shared_ptr<const Tree>;

struct Tree {
    enum class Kind { empty_word, letter_set, sequence, choice, repetition } kind;
    unsigned set = 0;              // letter_set: bit i stands for letters[i]; may be 0
    unsigned min = 0;              // repetition
    unsigned max = 0;              // repetition; `endless` for no upper end
    std::vector<TreePtr> children; // sequence, choice: two or more; repetition: one

    static constexpr unsigned endless = 1000;
};

struct TreeOptions {
    bool counts = true;     ///< {m,n}
    bool sets = true;       ///< dots, classes and the set without members; otherwise only single letters
    bool plus_and_optional = true;
};

TreePtr random_tree(std::mt19937& random, unsigned size, const TreeOptions& options = {});

/// The largest number of repetitions that lie inside each other.
unsigned repetition_depth(const Tree& tree);

/// Whether the tree describes the word (at most 30 symbols).
bool matches(const Tree& tree, const std::u32string& word);

/// The tree in standard notation. With `random`, parentheses that are not needed and different spellings of the same
/// set are sprinkled in. `shared` restricts the text to what std::regex understands in the same way.
std::string print_standard(const Tree& tree, std::mt19937* random = nullptr, bool shared = false);
/// The tree in textbook notation; only for trees without sets, counts, plus and optional parts.
std::string print_textbook(const Tree& tree, std::mt19937& random);

/// All words over the first `letter_count` letters up to a length, shortest first and in the order of the letters.
std::vector<std::u32string> all_words(std::size_t letter_count, std::size_t longest);

/// The number of states of the minimal complete DFA (dead state included), found by reversing and determinizing
/// twice. `letter_count` letters form the alphabet.
std::size_t minimal_size_by_reversal(const regauto::Automaton& automaton, std::size_t letter_count);

} // namespace reference
