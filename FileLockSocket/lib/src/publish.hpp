// Private to the library and its tests: the last step of writing a file.
#pragma once

#include <string>

namespace filelock {

enum class PublishStep { Rename, Link };

/// Gives `temporary` the name `name` within `directory`, atomically. Returns 0 or a value of errno, EEXIST if the
/// name is taken and `replace` is false. `first` lets tests start at the way for file systems without renameat2.
int publish(int directory, const std::string& temporary, const std::string& name, bool replace, PublishStep first);

} // namespace filelock
