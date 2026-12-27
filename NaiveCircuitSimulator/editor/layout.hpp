#pragma once

// Sizes that the drawing and the handling of the pointer share, in pixels, and the buttons.

#include "session.hpp"

namespace nodewise::editor::layout {

inline constexpr int strip_width = 72;  // the tools at the left edge
inline constexpr int tool_height = 42;
inline constexpr int panel_height = 104;  // the texts at the lower edge
inline constexpr int smallest_width = 640;
inline constexpr int smallest_height = tool_count * tool_height + panel_height;

struct ToolText {
    char key;
    const char* name;
};
// In the order of the enumeration Tool.
inline constexpr ToolText tools[] = {{'S', "select"}, {'X', "erase"},  {'R', "resistor"}, {'V', "voltage"}, {'I', "current"},
                                     {'C', "capac."}, {'L', "coil"},   {'D', "diode"},    {'W', "wire"}};
static_assert(sizeof tools / sizeof tools[0] == tool_count);

// The key of a tool that places parts is the letter of the part.
inline PartKind kind_of(Tool tool) { return *kind_of_letter(tools[static_cast<int>(tool)].key); }

}  // namespace nodewise::editor::layout
