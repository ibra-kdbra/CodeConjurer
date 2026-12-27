#pragma once

#include "base/output.h"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

namespace jsteps {

// The whole content of a file, or of standard input for "-". Throws FileError
// with the reason, and LimitReached if the file has more than `limit` bytes.
std::string readFile(const std::string& path, std::size_t limit);

// Writes what `print` gives out to a file, or to standard output for "-". Throws
// FileError.
void writeFile(const std::string& path, const std::function<void(Output&)>& print);
void writeFile(const std::string& path, std::string_view content);

// Whether two names lead to the same file, also over links. Devices and "-" do not count.
bool isSameFile(const std::string& one, const std::string& other);

// How a file is called in messages.
std::string shownName(const std::string& path);

}  // namespace jsteps
