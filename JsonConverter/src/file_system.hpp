#ifndef JSONCONVERTER_SRC_FILE_SYSTEM_HPP
#define JSONCONVERTER_SRC_FILE_SYSTEM_HPP

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace jsonconverter::file_system {

// The part of the file functions that depends on the operating system. Both throw
// std::system_error with the reason given by the system.

/// Stops after `max_bytes` + 1 bytes, so that the caller can see that there are too many.
std::string load(const std::filesystem::path& file, std::size_t max_bytes);

/// Replaces a file as a whole; see save_text().
void save(const std::filesystem::path& file, std::string_view text);

}  // namespace jsonconverter::file_system

#endif
