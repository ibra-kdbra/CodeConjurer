// Reading, writing and finding files.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "lanthorn/error.h"

namespace lanthorn {

// The whole content. Throws FileError with the reason, also for folders and for files above the limit.
std::string read_file(const std::string& path, std::uint64_t limit = std::uint64_t{4} << 30U);

// Replaces the file in one step: until everything is written and has reached the disk, the old content stays. A path that is no
// ordinary file, such as /dev/stdout, is written directly.
void write_file(const std::string& path, std::string_view content);

// Finds the files that scenes and models name. Names are relative to one of the folders and cannot leave it.
class Finder {
 public:
  // Folders are searched in the order in which they are added.
  void add(const std::string& folder);
  const std::vector<std::string>& folders() const { return folders_; }

  // The path of the file, or an empty text if no folder has it. Each file has only one such path, however the name is written.
  // Throws FileError for names that lead out of the folder.
  std::string find(const std::string& name) const;

 private:
  std::vector<std::string> folders_;
};

// Takes "." and ".." out of a relative name. Throws FileError if it is absolute, empty or leaves its folder.
std::string tidy_name(const std::string& name);
// Everything before the last slash, or "." without one.
std::string folder_of(const std::string& path);

}  // namespace lanthorn
