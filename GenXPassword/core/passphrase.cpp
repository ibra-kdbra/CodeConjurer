#include "passphrase.h"

#include "password.h"
#include "unicode.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace genx {

extern const char *const BUILT_IN_WORDS[2048];

const WordList &WordList::builtIn()
{
    static const WordList list{ [] {
        WordList words;
        words.words.assign(std::begin(BUILT_IN_WORDS), std::end(BUILT_IN_WORDS));
        return words;
    }() };
    return list;
}

namespace {

bool isBlank(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

std::string_view trimmed(std::string_view text)
{
    while (!text.empty() && isBlank(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && isBlank(text.back()))
        text.remove_suffix(1);
    return text;
}

} // namespace

WordList WordList::parse(std::string_view text)
{
    WordList list;
    std::unordered_set<std::string> seen;
    bool inPgpHeader{ false };

    if (text.substr(0, 3) == "\xEF\xBB\xBF")
        text.remove_prefix(3);

    for (std::size_t number{ 1 }; !text.empty(); ++number) {
        const std::size_t end{ text.find('\n') };
        std::string_view line{ trimmed(text.substr(0, end)) };
        text.remove_prefix(end == std::string_view::npos? text.size(): end + 1);

        // The original Diceware list is published as a signed message.
        if (line == "-----BEGIN PGP SIGNED MESSAGE-----") {
            inPgpHeader = true;
            continue;
        }
        if (line == "-----BEGIN PGP SIGNATURE-----")
            break;
        if (inPgpHeader) {
            inPgpHeader = !line.empty();
            continue;
        }
        if (line.empty() || line.front() == '#')
            continue;

        const std::size_t digits{ std::min(line.find_first_not_of("0123456789"), line.size()) };
        if (digits > 0 && digits < line.size() && isBlank(line[digits]))
            line = trimmed(line.substr(digits));

        if (line.size() > MAX_WORD_BYTES)
            throw WordListError{ "line " + std::to_string(number) + " is too long for a word" };
        const auto characters{ decodeUtf8(line) };
        if (!characters)
            throw WordListError{ "line " + std::to_string(number) + " is not valid UTF-8" };
        for (const char32_t c: *characters)
            if (isControlCharacter(c) || isSpace(c))
                throw WordListError{ "line " + std::to_string(number)
                                     + " holds more than one word or a control character" };
        // Such a word looks like another one, "input" with and without a soft hyphen for example, or like none at all.
        if (std::none_of(characters->begin(), characters->end(), isUsableCharacter)
            || std::any_of(characters->begin(), characters->end(), isInvisibleCharacter))
            throw WordListError{ "line " + std::to_string(number) + " holds invisible characters" };

        std::string word{ line };
        if (seen.insert(word).second)
            list.words.push_back(std::move(word));
    }
    return list;
}

PassphraseSampler::PassphraseSampler(const WordList &list, const PassphrasePolicy &policy)
    : list{ list }, policy{ policy }, exact{ true }
{
    using Reason = PolicyError::Reason;

    if (policy.words < MIN_WORDS || policy.words > MAX_WORDS)
        throw PolicyError{ Reason::WordCountOutOfRange,
                           "the number of words must be between " + std::to_string(MIN_WORDS) + " and "
                           + std::to_string(MAX_WORDS) };
    if (list.size() < 2)
        throw PolicyError{ Reason::NoWords, "the word list needs at least two different words" };

    const auto separator{ decodeUtf8(policy.separator) };
    if (!separator || policy.separator.size() > MAX_SEPARATOR_BYTES)
        throw PolicyError{ Reason::BadSeparator,
                           "the separator must be UTF-8 text of at most " + std::to_string(MAX_SEPARATOR_BYTES)
                           + " bytes" };
    // Whoever reads the passphrase has to be able to type it.
    const auto bad{ std::find_if_not(separator->begin(), separator->end(), isUsableCharacter) };
    if (bad != separator->end()) {
        PolicyError error{ Reason::BadSeparator,
                           codePointName(*bad)
                           + " cannot be part of the separator: it is invisible or merges with its neighbour" };
        error.character = *bad;
        throw error;
    }

    if (policy.words > 1) {
        std::vector<std::string> codes;
        codes.reserve(list.size());
        for (std::size_t i{ 0 }; i < list.size(); ++i)
            codes.push_back(std::string{ list[i] } + policy.separator);
        // Once sorted, everything between a text and a longer one starting with it starts with it as well,
        // so looking at neighbours is enough.
        std::sort(codes.begin(), codes.end());
        for (std::size_t i{ 1 }; i < codes.size() && exact; ++i)
            exact = codes[i].compare(0, codes[i - 1].size(), codes[i - 1]) != 0;
    }
}

SecretString PassphraseSampler::generate(UniformSource &random) const
{
    SecretString phrase;
    for (std::size_t i{ 0 }; i < policy.words; ++i) {
        if (i != 0)
            phrase.append(policy.separator);
        phrase.append(list[random.below(static_cast<std::uint32_t>(list.size()))]);
    }
    return phrase;
}

double PassphraseSampler::entropyBits() const
{
    return static_cast<double>(policy.words) * std::log2(static_cast<double>(list.size()));
}

} // namespace genx
