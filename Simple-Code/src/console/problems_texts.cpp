// Commands for the problems on texts.
#include "console/problem.hpp"
#include "core/utf8.hpp"
#include "methods/texts.hpp"

namespace algo {
namespace {

double cells(const std::u32string& a, const std::u32string& b) {
    return static_cast<double>(a.size()) * static_cast<double>(b.size());
}

void runEditDistance(Call& call) {
    const auto [a, b] = call.input.twoTexts(false);
    call.announceWork(cells(a, b), 5e8);
    call.answer.result(static_cast<std::uint64_t>(editDistance(a, b, call.steps)));
}

void runCommonSubsequence(Call& call) {
    const auto [a, b] = call.input.twoTexts(true);
    call.announceWork(cells(a, b), 2.5e8);
    const std::u32string common = longestCommonSubsequence(a, b, call.steps);
    call.answer.result(static_cast<std::uint64_t>(common.size()));
    call.answer.detail("text", encodeUtf8(common));
}

void runMissingSubsequence(Call& call) {
    const auto [a, b] = call.input.twoTexts(false);
    call.announceWork(cells(a, b), 1.8e8);
    const auto text = shortestMissingSubsequence(a, b, call.steps);
    if (!text) return call.answer.none();
    call.answer.result(static_cast<std::uint64_t>(text->size()));
    call.answer.detail("text", encodeUtf8(*text));
}

} // namespace

std::vector<Problem> textProblems() {
    const std::string group = "Texts";
    return {
        {"edit-distance", group, "fewest changes that turn one text into another", false, {}, runEditDistance},
        {"lcs", group, "longest common subsequence of two texts", false, {}, runCommonSubsequence},
        {"missing-subsequence", group, "shortest subsequence of A that is not one of B", false, {},
         runMissingSubsequence},
    };
}

} // namespace algo
