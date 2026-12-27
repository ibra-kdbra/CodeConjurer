#pragma once

#include <cstdint>

namespace jsteps {

// A place in a source text. Lines and columns start at 1 and columns count
// Unicode code points. Line 0 means "no position known".
struct Position {
    std::uint32_t line = 0;
    std::uint32_t column = 0;

    bool known() const { return line != 0; }
    friend bool operator==(Position a, Position b) { return a.line == b.line && a.column == b.column; }
    friend bool operator!=(Position a, Position b) { return !(a == b); }
    friend bool operator<(Position a, Position b) {
        return a.line != b.line ? a.line < b.line : a.column < b.column;
    }
};

}  // namespace jsteps
