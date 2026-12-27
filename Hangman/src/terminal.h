// The game with lines of text, for a terminal or for a pipe.
#pragma once

#include "session.h"

#include <iosfwd>
#include <string>

namespace hangman {

enum class TerminalEnd {
    Finished,   // end of the input or :quit
    BadInput,   // a line without end
    BadOutput,  // the output cannot be written
};

// One guess per line. `listName` is shown at the start; `isInteractive` adds a prompt.
TerminalEnd playInTerminal(Session& session, const std::string& listName, bool isInteractive, std::istream& in,
                           std::ostream& out);

} // namespace hangman
