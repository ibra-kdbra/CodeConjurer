#ifndef JSONCONVERTER_FILES_HPP
#define JSONCONVERTER_FILES_HPP

#include <jsonconverter/export.hpp>
#include <jsonconverter/read.hpp>
#include <jsonconverter/value.hpp>
#include <jsonconverter/write.hpp>

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace jsonconverter {

/// Reads a JSON file. Every Error names the file.
JSONCONVERTER_API Value read_file(const std::filesystem::path& file, const ReadOptions& options = {});
JSONCONVERTER_API ReadResult try_read_file(const std::filesystem::path& file, const ReadOptions& options = {});

/// Writes a JSON file in the way of save_text.
JSONCONVERTER_API void write_file(const std::filesystem::path& file, const Value& value, const WriteOptions& options = {});

/// All bytes of a file. More than `max_bytes` are an Error (input_too_large).
JSONCONVERTER_API std::string load_text(const std::filesystem::path& file, std::size_t max_bytes = ReadOptions::no_limit);

/// Replaces the content of a file as a whole: the text goes to a new file in the same directory,
/// is flushed to the disk and takes the name of the old file. If anything fails, an Error is
/// thrown and the old file is as it was. The permission bits stay, and a symbolic link stays a
/// link. Something that is no regular file, such as a pipe, is written directly, and so is a file
/// that is open already and named by its number, such as /dev/stdout or /dev/fd/3.
JSONCONVERTER_API void save_text(const std::filesystem::path& file, std::string_view text);

}  // namespace jsonconverter

#endif
