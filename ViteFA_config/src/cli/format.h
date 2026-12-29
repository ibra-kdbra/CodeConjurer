#pragma once

#include <initializer_list>
#include <string>
#include <utility>

#include "core/protocol.h"

namespace vitefa {

// Text and JSON forms of the results.

// {"a": 1, "b": "x"}: the values are JSON texts already.
std::string json_object(std::initializer_list<std::pair<const char*, std::string>> members);
template <class List, class Make>
std::string json_list(const List& list, Make make) {
  std::string text = "[";
  for (const auto& item : list) text += (text.size() > 1 ? ", " : "") + make(item);
  return text + "]";
}
inline std::string json_bool(bool value) { return value ? "true" : "false"; }

std::string json_setting(const Setting& setting, bool local);
std::string json_change(const ChangeLine& change);
std::string json_commit(const CommitLine& commit, bool local);
std::string json_environment(const EnvironmentInfo& info, bool local);

std::string text_difference(const ChangeLine& change);              // "~ a = 2 (was 1)"
std::string text_commit(const CommitLine& commit, bool local);      // one line for each setting

// The document of `export`, and its reader.
std::string export_document(const std::string& environment, const std::vector<Setting>& settings);
std::vector<Edit> read_document(const std::string& text, const std::string& file);  // throws Error(usage)

}  // namespace vitefa
