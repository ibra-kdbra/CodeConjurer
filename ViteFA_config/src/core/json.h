#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/limits.h"

namespace vitefa {

struct JsonError {
  std::size_t line = 0;
  std::size_t column = 0;  // in characters, starts at 1
  std::string text;

  bool empty() const { return line == 0; }
  std::string message() const;  // "line 1, column 1: expected '['"
};

struct JsonValue {
  enum class Kind { null, boolean, number, string, array, object };
  Kind kind = Kind::null;
  bool boolean = false;
  std::string text;  // contents of a string, or the characters of a number as they were written
  std::vector<JsonValue> items;
  std::vector<std::pair<std::string, JsonValue>> members;  // in the order of the text

  const JsonValue* find(std::string_view name) const;
};

enum class JsonOuter { any, array, object };

// RFC 8259 without extensions. Names that appear twice in one object, lone surrogates and nesting deeper than
// kMaxJsonDepth are errors.
JsonError check_json(std::string_view text, JsonOuter outer = JsonOuter::any);
JsonError parse_json(std::string_view text, JsonValue& result);

std::string json_quote(std::string_view text);

}  // namespace vitefa
