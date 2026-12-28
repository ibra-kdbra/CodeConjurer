// Static libraries: a chain of files in one, written by ar.
#pragma once

#include <string>
#include <vector>

#include "byte_view.h"

namespace abidump {

struct ArchiveMember {
    std::string name;
    ByteView bytes;
};

bool is_archive(ByteView bytes);

/// The files in an archive in their order, without its index and its table of long names. Understands the forms of GNU
/// and BSD. Throws DamagedFile, and UnsupportedFile for thin archives, which only hold the names of files.
std::vector<ArchiveMember> read_archive(ByteView bytes);

}  // namespace abidump
