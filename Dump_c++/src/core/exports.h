// Which symbols of a file other files can use.
#pragma once

#include <set>
#include <string_view>
#include <utility>

#include "elf_file.h"

namespace abidump {

/// In object files these are the global and weak definitions with default visibility. In linked files only the dynamic
/// table counts: a global function of a program is in the full table, but no library can call it.
class ExportList {
public:
    explicit ExportList(const ElfFile& file);
    bool contains(const Symbol& symbol) const;

private:
    bool is_object_;
    std::set<std::pair<std::string_view, std::uint64_t>> dynamic_;  // name and value
};

}  // namespace abidump
