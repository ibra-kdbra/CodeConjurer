#ifndef GENX_PASSPHRASE_H
#define GENX_PASSPHRASE_H

#include "random.h"
#include "secret.h"

#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace genx {

constexpr std::size_t MIN_WORDS{ 1 };
constexpr std::size_t MAX_WORDS{ 100 };
constexpr std::size_t DEFAULT_WORDS{ 7 };
constexpr std::size_t MAX_SEPARATOR_BYTES{ 64 };
constexpr std::size_t MAX_WORD_BYTES{ 256 };

class WordListError: public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

class WordList
{
public:
    // 2048 common English words, see data/words.cpp.
    static const WordList &builtIn();

    // UTF-8 text with one word per line, or "11111<tab>word" lines as used with dice. Empty lines,
    // "#" comments and a PGP signature around the list are skipped, repeated words count once.
    // Throws WordListError naming the line for anything else, words that look alike because of an invisible
    // character included.
    static WordList parse(std::string_view text);

    std::size_t size() const noexcept { return words.size(); }
    std::string_view operator[](std::size_t index) const { return words[index]; }

private:
    std::vector<std::string> words;
};

struct PassphrasePolicy
{
    std::size_t words{ DEFAULT_WORDS };
    std::string separator{ "-" };
};

// Picks every word independently and uniformly. The list must outlive the sampler.
class PassphraseSampler
{
public:
    // Throws PolicyError.
    PassphraseSampler(const WordList &list, const PassphrasePolicy &policy);

    SecretString generate(UniformSource &random) const;

    // words * log2(list size)
    double entropyBits() const;

    // True if no two different draws can give the same text, so entropyBits() is exact. Otherwise it is only an
    // upper limit: with an empty separator "in" + "put" and "input" may be the same. The check is
    // that no "word + separator" starts another one, which is always enough to read the words back.
    bool isEntropyExact() const noexcept { return exact; }

private:
    const WordList &list;
    PassphrasePolicy policy;
    bool exact;
};

} // namespace genx

#endif
