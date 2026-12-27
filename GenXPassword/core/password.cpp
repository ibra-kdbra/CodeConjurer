#include "password.h"

#include "unicode.h"

#include <algorithm>
#include <unordered_set>

namespace genx {

std::string_view classCharacters(CharClass characterClass) noexcept
{
    switch (characterClass) {
    case CharClass::Digits: return "0123456789";
    case CharClass::Symbols: return "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
    case CharClass::Lowercase: return "abcdefghijklmnopqrstuvwxyz";
    case CharClass::Uppercase: return "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    }
    return { };
}

std::string_view className(CharClass characterClass) noexcept
{
    switch (characterClass) {
    case CharClass::Digits: return "digits";
    case CharClass::Symbols: return "symbols";
    case CharClass::Lowercase: return "lowercase letters";
    case CharClass::Uppercase: return "uppercase letters";
    }
    return { };
}

std::string_view ambiguousCharacters() noexcept
{
    return "0Oo1Il|2Z5S8B'`\"";
}

PasswordSampler::PasswordSampler(const PasswordPolicy &policy)
    : length{ policy.length }
{
    using Reason = PolicyError::Reason;

    if (length < MIN_LENGTH || length > MAX_LENGTH)
        throw PolicyError{ Reason::LengthOutOfRange,
                           "the length must be between " + std::to_string(MIN_LENGTH) + " and "
                           + std::to_string(MAX_LENGTH) + " characters" };

    const std::unordered_set<char32_t> removed(policy.remove.begin(), policy.remove.end());
    std::unordered_set<char32_t> added;
    for (const char32_t c: policy.add) {
        if (removed.count(c) != 0)
            continue;
        if (!isUsableCharacter(c)) {
            PolicyError error{ Reason::UnusableCharacter,
                               codePointName(c) + " cannot be added: it is invisible or merges with its neighbour" };
            error.character = c;
            throw error;
        }
        added.insert(c);
    }

    // Characters already placed. A character that is both added and part of a selected class belongs to the class.
    std::unordered_set<char32_t> used;
    for (const CharClass characterClass: ALL_CLASSES) {
        if (!policy[characterClass])
            continue;
        std::u32string members;
        for (const char letter: classCharacters(characterClass)) {
            const char32_t c{ static_cast<unsigned char>(letter) };
            const bool ambiguous{ policy.avoidAmbiguous
                                  && ambiguousCharacters().find(letter) != std::string_view::npos };
            if (removed.count(c) == 0 && (!ambiguous || added.count(c) != 0)) {
                members.push_back(c);
                used.insert(c);
            }
        }
        if (!policy.requireEachClass) {
            others += members;
        } else if (!members.empty()) {
            required.push_back(std::move(members));
        } else {
            PolicyError error{ Reason::ClassEmptied,
                               "all " + std::string{ className(characterClass) }
                               + " were removed, but one is required in every password" };
            error.characterClass = characterClass;
            throw error;
        }
    }
    for (const char32_t c: policy.add)
        if (added.count(c) != 0 && used.insert(c).second)
            others.push_back(c);

    if (required.empty() && others.empty())
        throw PolicyError{ Reason::NoCharacters, "there are no characters left to build a password from" };

    if (required.size() > length) {
        PolicyError error{ Reason::TooShortForClasses,
                           std::to_string(length) + (length == 1? " character": " characters")
                           + " cannot hold one of each of the " + std::to_string(required.size())
                           + " selected kinds" };
        error.amount = required.size();
        throw error;
    }

    const std::size_t masks{ std::size_t{ 1 } << required.size() };
    ways.assign(length + 1, std::vector<BigUInt>(masks));
    ways[0][0] = BigUInt{ 1 };
    for (std::size_t left{ 1 }; left <= length; ++left) {
        for (std::size_t missing{ 0 }; missing < masks; ++missing) {
            BigUInt &cell{ ways[left][missing] };
            std::size_t free{ others.size() };
            for (std::size_t i{ 0 }; i < required.size(); ++i) {
                const std::size_t bit{ std::size_t{ 1 } << i };
                if ((missing & bit) != 0)
                    cell.addProduct(ways[left - 1][missing & ~bit], static_cast<std::uint32_t>(required[i].size()));
                else
                    free += required[i].size();
            }
            cell.addProduct(ways[left - 1][missing], static_cast<std::uint32_t>(free));
        }
    }
}

SecretString PasswordSampler::generate(UniformSource &random) const
{
    SecretString password;
    password.reserve(length * 4);

    const auto put{ [&password] (char32_t c) {
        char bytes[4];
        password.append({ bytes, encodeUtf8(c, bytes) });
        secureWipe(bytes, sizeof bytes);
    } };

    std::size_t missing{ (std::size_t{ 1 } << required.size()) - 1 };
    for (std::size_t left{ length }; left > 0; --left) {
        if (missing != 0) {
            // Subtract the weight of each missing class until the draw falls into one.
            BigUInt draw{ random.below(ways[left][missing]) };
            std::size_t chosen{ required.size() };
            for (std::size_t i{ 0 }; i < required.size() && chosen == required.size(); ++i) {
                const std::size_t bit{ std::size_t{ 1 } << i };
                if ((missing & bit) == 0)
                    continue;
                BigUInt weight;
                weight.addProduct(ways[left - 1][missing & ~bit], static_cast<std::uint32_t>(required[i].size()));
                if (draw < weight)
                    chosen = i;
                else
                    draw.subtract(weight);
            }
            if (chosen != required.size()) {
                const std::u32string &members{ required[chosen] };
                put(members[random.below(static_cast<std::uint32_t>(members.size()))]);
                missing &= ~(std::size_t{ 1 } << chosen);
                continue;
            }
        }

        // Any character that is not in a missing class.
        std::size_t free{ others.size() };
        for (std::size_t i{ 0 }; i < required.size(); ++i)
            if ((missing >> i & 1U) == 0)
                free += required[i].size();
        std::size_t index{ random.below(static_cast<std::uint32_t>(free)) };
        if (index < others.size()) {
            put(others[index]);
            continue;
        }
        index -= others.size();
        for (std::size_t i{ 0 }; i < required.size(); ++i) {
            if ((missing >> i & 1U) != 0)
                continue;
            if (index < required[i].size()) {
                put(required[i][index]);
                break;
            }
            index -= required[i].size();
        }
    }
    return password;
}

std::u32string PasswordSampler::alphabet() const
{
    std::u32string all;
    for (const std::u32string &members: required)
        all += members;
    return all + others;
}

Strength strengthOf(double entropyBits) noexcept
{
    if (entropyBits < 50.0)
        return Strength::Weak;
    if (entropyBits < 75.0)
        return Strength::Fair;
    if (entropyBits < 100.0)
        return Strength::Strong;
    return Strength::VeryStrong;
}

std::string_view strengthName(Strength strength) noexcept
{
    switch (strength) {
    case Strength::Weak: return "weak";
    case Strength::Fair: return "fair";
    case Strength::Strong: return "strong";
    case Strength::VeryStrong: return "very strong";
    }
    return { };
}

} // namespace genx
