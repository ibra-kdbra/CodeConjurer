#pragma once

#include <string>
#include <string_view>

namespace jsteps {

// "text" between double quotes with every character that could be mistaken
// written as an escape. The result is plain ASCII except for printable
// characters and is valid as a string of JSON, of JavaScript and of the
// assembly text.
std::string quoted(std::u16string_view units);
// The same for UTF-8; invalid bytes are shown as U+FFFD.
std::string quotedUtf8(std::string_view bytes);

}  // namespace jsteps
