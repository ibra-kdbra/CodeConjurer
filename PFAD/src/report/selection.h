// Which functions are reported.
#pragma once

#include "dwarf/program.h"

#include <string>
#include <string_view>
#include <vector>

namespace calltrace {

// `*` stands for any text, `?` for one character (not byte). The pattern must match the whole text.
bool matchesPattern(std::string_view pattern, std::string_view text);

class Selection {
public:
    enum class Subject { Function, File };

    void include(Subject subject, std::string pattern) { add(subject, true, std::move(pattern)); }
    void exclude(Subject subject, std::string pattern) { add(subject, false, std::move(pattern)); }

    // Remembers which patterns were of use.
    bool contains(const Function& function);
    // Patterns that did not match anything so far.
    std::vector<std::string> unusedPatterns() const;

private:
    struct Rule {
        Subject subject;
        bool includes;
        std::string pattern;
        bool wasUsed = false;
    };
    void add(Subject subject, bool includes, std::string pattern) {
        rules_.push_back({subject, includes, std::move(pattern)});
    }

    std::vector<Rule> rules_;
};

}  // namespace calltrace
