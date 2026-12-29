// Escapes free text, so that a reader or a tool sees exactly this text at a certain place.
#pragma once

#include <string>
#include <string_view>

namespace cgen {

using Filter = std::string (*)(std::string_view);

// Finds markdown, c_string, c_comment, make, cmake, pkgconfig or raw; nullptr for other names.
Filter find_filter(std::string_view name);

std::string markdown_text(std::string_view text);   // a line of Markdown (CommonMark and GitHub)
std::string c_string_text(std::string_view text);   // between the quotes of a C or C++ string
std::string c_comment_text(std::string_view text);  // in a comment of either kind
std::string make_text(std::string_view text);       // the value of a make variable, or a comment
std::string cmake_text(std::string_view text);      // between the quotes of a CMake argument
std::string pkgconfig_text(std::string_view text);  // a field of a pkg-config file

}  // namespace cgen
