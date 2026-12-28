// The argument of chmod: 755 or u+x,go-w.
#pragma once

#include <sys/types.h>

#include <optional>
#include <string_view>

namespace model {

// The new permissions of an entry that has `old_mode`. Nothing if the text means nothing. `mask` is the umask, which
// counts, as with the command of the system, when no letter of u, g, o, a stands in front: "+w". As there, a directory
// loses the bits for setting user and group only by "u-s" and "g-s".
std::optional<mode_t> parse_permissions(std::string_view text, mode_t old_mode, bool is_directory, mode_t mask);

}  // namespace model
