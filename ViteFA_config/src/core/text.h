#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitefa {

// Position of the first byte that does not belong to well-formed UTF-8.
std::optional<std::size_t> find_invalid_utf8(std::string_view text);

// Each check returns an empty text if the input is acceptable, otherwise the problem.
std::string check_environment_name(std::string_view name);
std::string check_setting_name(std::string_view name);
std::string check_key_name(std::string_view name);
std::string check_plain_text(std::string_view what, std::string_view text, std::size_t limit);
std::string check_value_text(std::string_view value);

// Control characters become \n, \t, \r or \xNN, so that the result is one line and harmless for a terminal.
std::string printable(std::string_view text);

// A pattern for many texts: '*' stands for any text, '?' for one character; everything else for itself. Both must be
// valid UTF-8. The time for a text is proportional to its length and never depends on what is in it.
class Glob {
 public:
  explicit Glob(std::string_view pattern);
  bool matches(std::string_view text) const;

 private:
  // The pattern without its '*' is a chain of steps. Bit i of a set: the text so far fits to the first i steps.
  using Set = std::vector<std::uint64_t>;
  std::size_t steps_ = 0;
  std::size_t words_ = 1;
  Set takes_;  // for each byte the steps that it can be, words_ words each
  Set stays_;  // before a '*': any byte keeps the bit
  Set rests_;  // behind a '?': the other bytes of its character keep the bit
};

std::string_view trim(std::string_view text);
bool starts_with(std::string_view text, std::string_view prefix);

// Digits only: no sign, no space, nothing after the number.
std::optional<std::uint64_t> parse_unsigned(std::string_view text);
std::optional<std::uint64_t> parse_size(std::string_view text);         // 512, 64K, 256M, 1G
std::optional<std::uint64_t> parse_milliseconds(std::string_view text);  // 500ms, 30s, 5m, 1h

std::string to_hex(std::string_view bytes);
std::optional<std::string> from_hex(std::string_view text);

// The candidate that is most similar to the word, or nothing if none is close.
std::string closest(std::string_view word, const std::vector<std::string>& candidates);

// RFC 3339 with seconds: 2026-03-14T09:26:53Z, or local time with offset.
std::string format_time(std::int64_t unix_milliseconds, bool local = false);
std::string format_duration(std::int64_t milliseconds);

}  // namespace vitefa
