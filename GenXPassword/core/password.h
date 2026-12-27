#ifndef GENX_PASSWORD_H
#define GENX_PASSWORD_H

#include "biguint.h"
#include "random.h"
#include "secret.h"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace genx {

constexpr std::size_t MIN_LENGTH{ 1 };
constexpr std::size_t MAX_LENGTH{ 512 };
constexpr std::size_t DEFAULT_LENGTH{ 32 };

enum class CharClass { Digits, Symbols, Lowercase, Uppercase };
constexpr std::size_t CLASS_COUNT{ 4 };
constexpr std::array<CharClass, CLASS_COUNT> ALL_CLASSES{
    CharClass::Digits, CharClass::Symbols, CharClass::Lowercase, CharClass::Uppercase
};

std::string_view classCharacters(CharClass characterClass) noexcept;
std::string_view className(CharClass characterClass) noexcept;

// Characters that are easily taken for one another: 0Oo 1Il| 2Z 5S 8B '`"
std::string_view ambiguousCharacters() noexcept;

struct PasswordPolicy
{
    std::size_t length{ DEFAULT_LENGTH };
    std::array<bool, CLASS_COUNT> classes{ { true, true, true, true } };
    // Leaves ambiguousCharacters() out of the classes. Characters in add stay: they were asked for by name.
    bool avoidAmbiguous{ false };
    // At least one character of every selected class in every password.
    bool requireEachClass{ true };
    // Applied after the classes, in this order, so remove always wins.
    std::u32string add, remove;

    bool &operator[](CharClass c) { return classes[static_cast<std::size_t>(c)]; }
    bool operator[](CharClass c) const { return classes[static_cast<std::size_t>(c)]; }
};

// The request cannot be met. what() is an English sentence; the other members let a GUI translate it.
class PolicyError: public std::invalid_argument
{
public:
    enum class Reason {
        LengthOutOfRange,  // length is not within MIN_LENGTH..MAX_LENGTH
        NoCharacters,      // nothing selected, or everything removed again
        ClassEmptied,      // characterClass is required, but all of its characters were removed
        TooShortForClasses,// amount classes are required, more than length
        UnusableCharacter, // character was added but isUsableCharacter() refuses it
        NoWords,           // word list with fewer than two different words
        WordCountOutOfRange,
        BadSeparator,
    };

    PolicyError(Reason reason, const std::string &message): std::invalid_argument{ message }, reason{ reason } { }

    Reason reason;
    CharClass characterClass{ CharClass::Digits };
    std::size_t amount{ 0 };
    // For UnusableCharacter, and for BadSeparator if a single character is to blame.
    char32_t character{ 0 };
};

// Draws passwords so that every password the policy allows is equally likely.
//
// Forcing "one digit, one symbol, ..." in and shuffling would not be uniform: passwords with exactly one digit
// would come up more often than their share. Instead, the constructor counts how many ways there are to finish
// a password with r characters left while the classes in M are still missing:
//
//   ways(r, M) = others(M) * ways(r-1, M) + sum over c in M of size(c) * ways(r-1, M without c)
//   ways(0, {}) = 1, ways(0, M) = 0 otherwise
//
// where others(M) counts the characters outside the missing classes. generate() then walks from the first
// character to the last. It picks "other" or "missing class c" with the weight of its term above, then one
// character uniformly inside that group. The product of all these probabilities telescopes to
// 1 / ways(length, all required classes), the same for every allowed password. Entropy is log2 of that count.
class PasswordSampler
{
public:
    // Throws PolicyError.
    explicit PasswordSampler(const PasswordPolicy &policy);

    SecretString generate(UniformSource &random) const;

    // Number of different passwords the policy allows, all equally likely.
    const BigUInt &count() const { return ways.back().back(); }
    double entropyBits() const { return count().log2(); }

    // Every character that can appear, in the order of the classes, then the added ones.
    std::u32string alphabet() const;

private:
    // Characters outside the classes that must appear.
    std::u32string others;
    // One entry for every class that must appear.
    std::vector<std::u32string> required;
    // ways[r][M], M as a bit mask over required
    std::vector<std::vector<BigUInt>> ways;
    std::size_t length;
};

enum class Strength { Weak, Fair, Strong, VeryStrong };

// Limits at 50, 75 and 100 bits. At 10^12 guesses per second, trying all of 2^50 values takes
// 19 minutes, 2^75 takes 1200 years and 2^100 takes 4 * 10^10 years.
Strength strengthOf(double entropyBits) noexcept;
std::string_view strengthName(Strength strength) noexcept;

} // namespace genx

#endif
