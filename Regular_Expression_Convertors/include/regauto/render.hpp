#pragma once

#include <iosfwd>
#include <string>

#include "regauto/automaton.hpp"
#include "regauto/limits.hpp"

namespace regauto {

enum class Format {
    table, ///< for people
    dot,   ///< input for Graphviz
    json,
    plain, ///< numbers in fixed lines, deterministic automata only
};

struct RenderOptions {
    /// Text to name in the output, usually the expression; UTF-8. Left out if empty.
    std::string expression = {};
    Limits limits = {};
};

/// Throws Error if the format cannot show the automaton: `plain` needs a deterministic automaton and a small
/// alphabet, and `table` refuses more cells than limits.max_transitions. In that case nothing was written.
void render(std::ostream& out, const Automaton& automaton, Format format, const RenderOptions& options = {});
std::string render(const Automaton& automaton, Format format, const RenderOptions& options = {});

} // namespace regauto
