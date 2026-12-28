#include "report/selection.h"

namespace calltrace {

namespace {

std::size_t nextCharacter(std::string_view text, std::size_t position) {
    ++position;
    while (position < text.size() && (static_cast<unsigned char>(text[position]) & 0xc0) == 0x80) ++position;
    return position;
}

bool matchesFile(const std::string& pattern, const Function& function) {
    if (matchesPattern(pattern, function.file) || matchesPattern(pattern, function.fullPath)) return true;
    if (pattern.find('/') != std::string::npos) return false;
    return matchesPattern(pattern, std::string_view(function.file).substr(function.file.rfind('/') + 1));
}

}  // namespace

bool matchesPattern(std::string_view pattern, std::string_view text) {
    // After a mismatch only the last star has to be tried again, so the time grows with the product of the lengths.
    std::size_t p = 0;
    std::size_t t = 0;
    std::size_t star = std::string_view::npos;
    std::size_t retry = 0;
    while (t < text.size()) {
        if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            retry = t;
        } else if (p < pattern.size() && pattern[p] == '?') {
            ++p;
            t = nextCharacter(text, t);
        } else if (p < pattern.size() && pattern[p] == text[t]) {
            ++p;
            ++t;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            t = retry = nextCharacter(text, retry);
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

bool Selection::contains(const Function& function) {
    bool hasRule[2] = {false, false};
    bool isIncluded[2] = {false, false};
    bool isExcluded = false;
    for (Rule& rule : rules_) {
        const bool matches = rule.subject == Subject::Function ? matchesPattern(rule.pattern, function.name)
                                                                : matchesFile(rule.pattern, function);
        rule.wasUsed = rule.wasUsed || matches;
        const std::size_t index = rule.subject == Subject::Function ? 0 : 1;
        if (rule.includes) {
            hasRule[index] = true;
            isIncluded[index] = isIncluded[index] || matches;
        } else {
            isExcluded = isExcluded || matches;
        }
    }
    return !isExcluded && (!hasRule[0] || isIncluded[0]) && (!hasRule[1] || isIncluded[1]);
}

std::vector<std::string> Selection::unusedPatterns() const {
    std::vector<std::string> out;
    for (const Rule& rule : rules_)
        if (!rule.wasUsed) out.push_back(rule.pattern);
    return out;
}

}  // namespace calltrace
