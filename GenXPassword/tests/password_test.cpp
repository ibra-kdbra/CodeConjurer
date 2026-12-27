#include "password.h"
#include "test_sources.h"
#include "unicode.h"

#include <cmath>
#include <map>
#include <set>

#include <gtest/gtest.h>

using namespace genx;

namespace {

std::u32string decode(const SecretString &text)
{
    return decodeUtf8(text.view()).value();
}

std::u32string widen(std::string_view text)
{
    return { text.begin(), text.end() };
}

// Everything in the class except keep.
std::u32string allBut(CharClass characterClass, std::string_view keep)
{
    std::u32string rest;
    for (const char c: classCharacters(characterClass))
        if (keep.find(c) == std::string_view::npos)
            rest.push_back(static_cast<char32_t>(c));
    return rest;
}

// Small alphabet: the characters in kept are left in their classes, extra is added on top.
PasswordPolicy tinyPolicy(std::size_t length, std::string_view kept, const std::u32string &extra)
{
    PasswordPolicy policy;
    policy.length = length;
    policy.add = extra;
    for (const CharClass c: ALL_CLASSES) {
        const std::u32string rest{ allBut(c, kept) };
        policy[c] = rest.size() != classCharacters(c).size();
        if (policy[c])
            policy.remove += rest;
    }
    return policy;
}

// Independent definition of an allowed password: written down by trying all strings.
std::set<std::u32string> allowedPasswords(const PasswordPolicy &policy, const std::u32string &alphabet)
{
    std::set<std::u32string> allowed;
    std::vector<std::size_t> digits(policy.length, 0);
    for (;;) {
        std::u32string candidate;
        for (const std::size_t digit: digits)
            candidate.push_back(alphabet[digit]);
        bool ok{ true };
        for (const CharClass c: ALL_CLASSES)
            if (policy.requireEachClass && policy[c])
                ok = ok && candidate.find_first_of(widen(classCharacters(c))) != std::u32string::npos;
        if (ok)
            allowed.insert(candidate);
        std::size_t i{ 0 };
        while (i < digits.size() && ++digits[i] == alphabet.size())
            digits[i++] = 0;
        if (i == digits.size())
            return allowed;
    }
}

struct TinyCase { std::size_t length; const char *kept; const char32_t *extra; };

// Kept small: the number of choice sequences grows into the millions with one more character.
const TinyCase TINY_CASES[]{
    { 1, "01", U"" }, { 3, "01", U"" }, { 2, "01a", U"" }, { 4, "01a", U"" }, { 3, "01abc", U"" },
    { 3, "0a", U"\u20AC" }, { 4, "0aB", U"" }, { 4, "0aBC", U"" }, { 4, "0aB", U"\U0001F512" },
    { 3, "0!aB", U"" }, { 4, "0!aB", U"" }, { 4, "01!aB", U"\u00E9" }, { 4, "", U"xyz" },
};

} // namespace

// The central claim, checked without any statistics: go through every sequence of random choices, add up the exact
// probability of every password, and compare it with 1 / (number of allowed passwords).
TEST(PasswordSampler, GuaranteedConstructionIsExactlyUniform)
{
    for (const TinyCase &tiny: TINY_CASES) {
        for (const bool guarantee: { true, false }) {
            PasswordPolicy policy{ tinyPolicy(tiny.length, tiny.kept, tiny.extra) };
            policy.requireEachClass = guarantee;
            SCOPED_TRACE(std::string{ tiny.kept } + " length " + std::to_string(tiny.length)
                         + (guarantee? " with": " without") + " guarantee");
            const std::size_t kinds{ std::string{ tiny.kept }.size() };
            if (guarantee && kinds == 4 && tiny.length < 4) {
                EXPECT_THROW(PasswordSampler{ policy }, PolicyError);
                continue;
            }
            const PasswordSampler sampler{ policy };
            const std::set<std::u32string> allowed{ allowedPasswords(policy, sampler.alphabet()) };

            std::uint64_t common{ 1 };
            AllChoices choices;
            do {
                sampler.generate(choices);
                common = std::lcm(common, choices.denominator());
            } while (choices.advance());

            std::map<std::u32string, std::uint64_t> weight;
            AllChoices again;
            do {
                const std::u32string password{ decode(sampler.generate(again)) };
                weight[password] += common / again.denominator();
            } while (again.advance());

            ASSERT_EQ(weight.size(), allowed.size());
            for (const auto &[password, share]: weight) {
                ASSERT_EQ(allowed.count(password), 1U);
                ASSERT_EQ(share * allowed.size(), common);
            }
            EXPECT_EQ(sampler.count().toDecimal(), std::to_string(allowed.size()));
            EXPECT_DOUBLE_EQ(sampler.entropyBits(), std::log2(static_cast<double>(allowed.size())));
        }
    }
}

// Shows that the test above can fail: the common recipe "one of each class, fill up, shuffle" is not uniform.
// "0aaa" has one digit and three letters that can have been the forced ones, 1 * 3 ways, but "01aa" has 2 * 2.
TEST(PasswordSampler, ForcingOneOfEachAndShufflingIsNotUniform)
{
    const std::u32string digits{ U"01" }, letters{ U"a" }, all{ U"01a" };
    constexpr std::uint64_t PATHS{ 2 * 1 * 3 * 3 * 4 * 3 * 2 };
    std::map<std::u32string, std::uint64_t> weight;
    AllChoices choices;
    do {
        std::u32string password;
        password.push_back(digits[choices.below(2U)]);
        password.push_back(letters[choices.below(1U)]);
        password.push_back(all[choices.below(3U)]);
        password.push_back(all[choices.below(3U)]);
        for (std::uint32_t i{ 3 }; i > 0; --i)
            std::swap(password[i], password[choices.below(i + 1)]);
        weight[password] += PATHS / choices.denominator();
    } while (choices.advance());
    ASSERT_EQ(weight.size(), 64U);
    EXPECT_EQ(weight[U"0aaa"] * 4, weight[U"01aa"] * 3);
}

TEST(PasswordSampler, CountsLikeInclusionExclusion)
{
    // Python: sum((-1)**len(S) * (94 - sum(S))**L for all subsets S of (10, 32, 26, 26))
    const struct { std::size_t length; const char *count; double bits; } expected[]{
        { 4, "5191680", 22.3077700318907 },
        { 8, "2807657387458560", 51.31828832064395 },
        { 16, "30583281110353122281067034705920", 104.5925141352476 },
        { 20, "2585908648140078948280078326668093030400", 130.92586701086623 },
        { 32, "1342833693314642788844109256525871048073900913411074915607511040", 209.70675061946218 },
    };
    for (const auto &row: expected) {
        PasswordPolicy policy;
        policy.length = row.length;
        const PasswordSampler sampler{ policy };
        EXPECT_EQ(sampler.count().toDecimal(), row.count);
        EXPECT_NEAR(sampler.entropyBits(), row.bits, 1e-9);
        policy.requireEachClass = false;
        EXPECT_NEAR(PasswordSampler{ policy }.entropyBits(),
                    static_cast<double>(row.length) * std::log2(94.0), 1e-9);
    }
    PasswordPolicy policy;
    policy.length = 12;
    policy.avoidAmbiguous = true;
    EXPECT_EQ(PasswordSampler{ policy }.count().toDecimal(), "26430889365907118104320");

    // Doubles would be useless here: 20094^4 - ... cancels down to 5191680.
    policy = PasswordPolicy{ };
    policy.length = 4;
    for (char32_t c{ 0x4E00 }; c < 0x4E00 + 20000; ++c)
        policy.add.push_back(c);
    const PasswordSampler sampler{ policy };
    EXPECT_EQ(sampler.alphabet().size(), 20094U);
    EXPECT_EQ(sampler.count().toDecimal(), "5191680");
}

TEST(PasswordSampler, EveryPasswordHasEveryClass)
{
    SeededSource source{ 42 };
    UniformSampler random{ source };
    for (const std::size_t length: { 4U, 5U, 8U, 32U, 512U }) {
        PasswordPolicy policy;
        policy.length = length;
        const PasswordSampler sampler{ policy };
        for (int i{ 0 }; i < (length == 512? 20: 2000); ++i) {
            const std::u32string password{ decode(sampler.generate(random)) };
            ASSERT_EQ(password.size(), length);
            for (const CharClass c: ALL_CLASSES)
                ASSERT_NE(password.find_first_of(widen(classCharacters(c))), std::u32string::npos);
        }
    }
}

TEST(PasswordSampler, CharactersPassChiSquare)
{
    PasswordPolicy policy;
    policy.length = 20;
    policy.requireEachClass = false;
    const PasswordSampler sampler{ policy };
    const std::u32string alphabet{ sampler.alphabet() };
    ASSERT_EQ(alphabet.size(), 94U);

    std::vector<std::uint64_t> first(94, 0), last(94, 0), any(94, 0);
    SeededSource source{ 99 };
    UniformSampler random{ source };
    for (int i{ 0 }; i < 47000; ++i) {
        const std::u32string password{ decode(sampler.generate(random)) };
        ++first[alphabet.find(password.front())];
        ++last[alphabet.find(password.back())];
        for (const char32_t c: password)
            ++any[alphabet.find(c)];
    }
    // 93 degrees of freedom, 10 standard deviations of 13.6 above the mean.
    EXPECT_LT(chiSquare(first), 229.0);
    EXPECT_LT(chiSquare(last), 229.0);
    EXPECT_LT(chiSquare(any), 229.0);
}

// With a guarantee the first position must not favour any class: by symmetry every position has the same distribution.
TEST(PasswordSampler, GuaranteeDoesNotFavourPositions)
{
    PasswordPolicy policy;
    policy.length = 6;
    const PasswordSampler sampler{ policy };
    std::vector<std::uint64_t> digitAt(6, 0);
    SeededSource source{ 5 };
    UniformSampler random{ source };
    for (int i{ 0 }; i < 60000; ++i) {
        const SecretString password{ sampler.generate(random) };
        for (std::size_t at{ 0 }; at < 6; ++at)
            if (password.view()[at] >= '0' && password.view()[at] <= '9')
                ++digitAt[at];
    }
    // 5 degrees of freedom, standard deviation 3.2.
    EXPECT_LT(chiSquare(digitAt), 5.0 + 10.0 * 3.2);
}

TEST(PasswordSampler, AddsAndRemovesUnicodeOnce)
{
    PasswordPolicy policy;
    policy.length = 200;
    policy[CharClass::Symbols] = policy[CharClass::Uppercase] = false;
    policy.add = U"\u20AC\U0001F512\u20ACa\u00E9ZZ0";
    policy.remove = U"\u00E9b9b\u0301";
    const PasswordSampler sampler{ policy };
    EXPECT_EQ(sampler.alphabet(), U"012345678acdefghijklmnopqrstuvwxyz\u20AC\U0001F512Z");

    SeededSource source{ 3 };
    UniformSampler random{ source };
    std::set<char32_t> seen;
    for (int i{ 0 }; i < 50; ++i)
        for (const char32_t c: decode(sampler.generate(random)))
            seen.insert(c);
    const std::u32string alphabet{ sampler.alphabet() };
    EXPECT_EQ(seen, std::set<char32_t>(alphabet.begin(), alphabet.end()));
}

TEST(PasswordSampler, AmbiguousCharactersStayOutUnlessAdded)
{
    PasswordPolicy policy;
    policy.avoidAmbiguous = true;
    const std::u32string alphabet{ PasswordSampler{ policy }.alphabet() };
    EXPECT_EQ(alphabet.size(), 94U - ambiguousCharacters().size());
    EXPECT_EQ(alphabet.find_first_of(widen(ambiguousCharacters())), std::u32string::npos);

    policy.add = U"0";
    EXPECT_NE(PasswordSampler{ policy }.alphabet().find(U'0'), std::u32string::npos);
    policy.remove = U"0";
    EXPECT_EQ(PasswordSampler{ policy }.alphabet().find(U'0'), std::u32string::npos);
}

TEST(PasswordSampler, SameBytesGiveTheSamePassword)
{
    PasswordPolicy policy;
    const PasswordSampler sampler{ policy };
    SeededSource a{ 11 }, b{ 11 }, c{ 12 };
    UniformSampler ra{ a }, rb{ b }, rc{ c };
    const SecretString first{ sampler.generate(ra) };
    EXPECT_EQ(first.view(), sampler.generate(rb).view());
    EXPECT_NE(first.view(), sampler.generate(rc).view());
}

TEST(PasswordSampler, FailingRandomnessIsAnError)
{
    FailingSource source;
    UniformSampler random{ source };
    EXPECT_THROW(PasswordSampler{ PasswordPolicy{ } }.generate(random), RandomError);
}

TEST(PasswordSampler, ExplainsImpossibleRequests)
{
    const auto reasonOf{ [] (const PasswordPolicy &policy) {
        try {
            const PasswordSampler sampler{ policy };
        } catch (const PolicyError &error) {
            EXPECT_STRNE(error.what(), "");
            return error;
        }
        ADD_FAILURE() << "accepted";
        return PolicyError{ PolicyError::Reason::NoWords, "accepted" };
    } };

    PasswordPolicy policy;
    policy.length = 0;
    EXPECT_EQ(reasonOf(policy).reason, PolicyError::Reason::LengthOutOfRange);
    policy.length = 513;
    EXPECT_EQ(reasonOf(policy).reason, PolicyError::Reason::LengthOutOfRange);

    policy.length = 3;
    EXPECT_EQ(reasonOf(policy).reason, PolicyError::Reason::TooShortForClasses);
    EXPECT_EQ(reasonOf(policy).amount, 4U);
    policy.requireEachClass = false;
    EXPECT_NO_THROW(PasswordSampler{ policy });

    policy = PasswordPolicy{ };
    policy.remove = U"0123456789";
    EXPECT_EQ(reasonOf(policy).reason, PolicyError::Reason::ClassEmptied);
    EXPECT_EQ(reasonOf(policy).characterClass, CharClass::Digits);
    policy.requireEachClass = false;
    EXPECT_NO_THROW(PasswordSampler{ policy });

    policy = PasswordPolicy{ };
    policy.classes = { };
    EXPECT_EQ(reasonOf(policy).reason, PolicyError::Reason::NoCharacters);
    policy.add = U"xy";
    EXPECT_NO_THROW(PasswordSampler{ policy });
    policy.remove = U"yx";
    EXPECT_EQ(reasonOf(policy).reason, PolicyError::Reason::NoCharacters);

    policy = PasswordPolicy{ };
    policy.add = U"\u200B";
    EXPECT_EQ(reasonOf(policy).reason, PolicyError::Reason::UnusableCharacter);
    EXPECT_EQ(reasonOf(policy).character, U'\u200B');
}

TEST(Strength, HasFixedLimits)
{
    EXPECT_EQ(strengthOf(0.0), Strength::Weak);
    EXPECT_EQ(strengthOf(49.9), Strength::Weak);
    EXPECT_EQ(strengthOf(50.0), Strength::Fair);
    EXPECT_EQ(strengthOf(75.0), Strength::Strong);
    EXPECT_EQ(strengthOf(100.0), Strength::VeryStrong);
}
