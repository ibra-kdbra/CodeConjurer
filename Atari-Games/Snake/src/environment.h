#pragma once

#include <cstdlib>
#include <optional>
#include <string>

namespace snake {

/// The value of an environment variable; an empty one counts as missing.
inline std::optional<std::string> environment(const char* name)
{
    const char* value = std::getenv(name);
    if (value == nullptr || *value == '\0')
        return std::nullopt;
    return std::string(value);
}

} // namespace snake
