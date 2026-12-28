// What a terminal can do, judged by the variable TERM.
#pragma once

#include <string>
#include <vector>

#include "term/painter.hpp"

namespace term {

struct TerminalType {
    bool usable = false;
    ColorDepth colors = ColorDepth::none;
    std::string problem;  // why it is not usable
};

// Looks for the entry of the terminal in the directories of the terminfo database. A terminal is usable if its entry
// contains the standard sequence for moving the cursor. Without an entry the usual names are accepted.
TerminalType examine_terminal(const std::string& name, const std::vector<std::string>& directories);

// The directories in which this computer keeps terminfo entries, those of the user first.
std::vector<std::string> terminfo_directories();

}  // namespace term
