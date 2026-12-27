// One picture as plain text, for a terminal without full-screen use, a file or another program.
#pragma once

#include <string>
#include <vector>

#include "model/snapshot.hpp"

namespace report {

struct TextSettings {
    bool per_core = false;
    bool utf8 = true;  // otherwise everything outside ASCII becomes a question mark
};

// `positions` are the processes to list, in this order. Lines are never cut.
std::string text_report(const model::Snapshot& snapshot, const std::vector<std::size_t>& positions,
                        const TextSettings& settings);

}  // namespace report
