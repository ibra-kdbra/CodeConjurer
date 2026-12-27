// File names that come from somewhere else: which ones may be used, and how to show them.
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace filelock {

/// Text that is safe to print: control bytes, invalid UTF-8 and characters that reorder or hide text are
/// replaced by \xNN, a backslash by two.
std::string printable(std::string_view text);

/// Why a name offered by a peer is refused, or nothing if it may be used as it is. A bad name is never repaired:
/// a repaired one could collide with a file its owner chose.
std::optional<std::string> offeredNameProblem(std::string_view name);

/// Why a name chosen by the local user cannot be one component of a path, or nothing.
std::optional<std::string> componentProblem(std::string_view name);

struct SplitPath {
    std::string directory; // "." if the path has none
    std::string name;      // empty if the path ends in a slash
};
SplitPath splitPath(std::string_view path);

} // namespace filelock
