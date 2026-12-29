// The problems on texts, compared with methods that try everything.
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <set>

#include "methods/texts.hpp"
#include "random.hpp"

using namespace algo;

namespace {

std::u32string randomText(Random& random, std::size_t longest, int letters) {
    std::u32string text(random.size(0, longest), U'a');
    for (char32_t& c : text) c = U'a' + static_cast<char32_t>(random.integer(0, letters - 1));
    return text;
}

bool isSubsequence(const std::u32string& part, const std::u32string& whole) {
    std::size_t next = 0;
    for (const char32_t c : whole)
        if (next < part.size() && part[next] == c) ++next;
    return next == part.size();
}

std::set<std::u32string> allSubsequences(const std::u32string& text) {
    std::set<std::u32string> all;
    for (std::size_t bits = 0; bits < (std::size_t{1} << text.size()); ++bits) {
        std::u32string part;
        for (std::size_t i = 0; i < text.size(); ++i)
            if (((bits >> i) & 1u) != 0) part += text[i];
        all.insert(part);
    }
    return all;
}

} // namespace

TEST(EditDistance, AgreesWithPlainRecursion) {
    Random random(10);
    const std::function<std::size_t(const std::u32string&, std::size_t, const std::u32string&, std::size_t)> slow =
        [&](const std::u32string& a, std::size_t i, const std::u32string& b, std::size_t j) -> std::size_t {
        if (i == a.size()) return b.size() - j;
        if (j == b.size()) return a.size() - i;
        const std::size_t keep = slow(a, i + 1, b, j + 1) + (a[i] == b[j] ? 0 : 1);
        return std::min({keep, slow(a, i + 1, b, j) + 1, slow(a, i, b, j + 1) + 1});
    };
    for (int i = 0; i < 1500; ++i) {
        const std::u32string a = randomText(random, 6, 3);
        const std::u32string b = randomText(random, 6, 3);
        ASSERT_EQ(editDistance(a, b), slow(a, 0, b, 0));
    }
    EXPECT_EQ(editDistance(U"", U"abc"), 3u);
    EXPECT_EQ(editDistance(U"", U""), 0u);
    EXPECT_EQ(editDistance(U"gr\u00F6\u00DFe", U"gr\u00F6sse"), 2u);
}

TEST(LongestCommonSubsequence, AgreesWithTryingEverything) {
    Random random(11);
    for (int i = 0; i < 1500; ++i) {
        const std::u32string a = randomText(random, 9, 3);
        const std::u32string b = randomText(random, 9, 3);
        std::size_t longest = 0;
        for (const std::u32string& part : allSubsequences(a))
            if (isSubsequence(part, b)) longest = std::max(longest, part.size());
        const std::u32string found = longestCommonSubsequence(a, b);
        ASSERT_EQ(found.size(), longest);
        ASSERT_TRUE(isSubsequence(found, a));
        ASSERT_TRUE(isSubsequence(found, b));
    }
}

TEST(MissingSubsequence, AgreesWithTryingEverything) {
    Random random(12);
    int missing = 0;
    for (int i = 0; i < 3000; ++i) {
        const std::u32string a = randomText(random, 8, 1 + i % 3);
        const std::u32string b = randomText(random, 10, 1 + i % 3);
        std::optional<std::u32string> best;
        for (const std::u32string& part : allSubsequences(a)) // in order, so the first one of a length wins
            if (!isSubsequence(part, b) && (!best || part.size() < best->size())) best = part;
        ASSERT_EQ(shortestMissingSubsequence(a, b), best);
        missing += best ? 1 : 0;
    }
    EXPECT_GT(missing, 500);
    EXPECT_LT(missing, 2900);
}

TEST(Texts, FiveThousandCharacters) {
    Random random(13);
    std::u32string a(5000, U'a');
    std::u32string b(5000, U'a');
    for (char32_t& c : a) c = static_cast<char32_t>(random.integer(0x400, 0x420));
    for (char32_t& c : b) c = static_cast<char32_t>(random.integer(0x400, 0x420));
    const std::u32string common = longestCommonSubsequence(a, b);
    EXPECT_TRUE(isSubsequence(common, a) && isSubsequence(common, b));
    // Everything that is not in the common part can be replaced or removed.
    EXPECT_LE(editDistance(a, b), 2 * (5000 - common.size()));
    const auto missing = shortestMissingSubsequence(a, b);
    ASSERT_TRUE(missing.has_value());
    EXPECT_TRUE(isSubsequence(*missing, a));
    EXPECT_FALSE(isSubsequence(*missing, b));
}
