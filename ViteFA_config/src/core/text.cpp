#include "core/text.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "core/limits.h"

namespace vitefa {
namespace {

// Length of the well-formed sequence at the start of the text, 0 if there is none.
std::size_t utf8_sequence(std::string_view text) {
  const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
  const unsigned first = byte(0);
  if (first < 0x80) return 1;
  std::size_t length = 0;
  unsigned low = 0x80;
  unsigned high = 0xBF;
  if (first >= 0xC2 && first <= 0xDF) {
    length = 2;
  } else if (first >= 0xE0 && first <= 0xEF) {
    length = 3;
    if (first == 0xE0) low = 0xA0;   // no overlong forms
    if (first == 0xED) high = 0x9F;  // no surrogates
  } else if (first >= 0xF0 && first <= 0xF4) {
    length = 4;
    if (first == 0xF0) low = 0x90;
    if (first == 0xF4) high = 0x8F;  // not above U+10FFFF
  } else {
    return 0;
  }
  if (text.size() < length) return 0;
  if (byte(1) < low || byte(1) > high) return 0;
  for (std::size_t i = 2; i < length; ++i) {
    if (byte(i) < 0x80 || byte(i) > 0xBF) return 0;
  }
  return length;
}

// C0, DEL and C1 (U+0080 to U+009F, which some terminals obey as well).
bool is_control(std::string_view sequence) {
  const auto first = static_cast<unsigned char>(sequence[0]);
  if (sequence.size() == 1) return first < 0x20 || first == 0x7F;
  return sequence.size() == 2 && first == 0xC2 && static_cast<unsigned char>(sequence[1]) < 0xA0;
}

std::string invalid_utf8_message(std::size_t position) {
  return "is not valid UTF-8, see byte " + std::to_string(position + 1);
}

std::string check_simple_name(std::string_view what, std::string_view name, std::size_t limit) {
  const std::string shown = std::string(what) + " '" + printable(name.substr(0, limit)) + (name.size() > limit ? "..." : "") + "'";
  if (name.empty()) return std::string(what) + " is empty";
  if (name.size() > limit) {
    return shown + " has " + std::to_string(name.size()) + " bytes, " + std::to_string(limit) + " are allowed";
  }
  if (name[0] == '-' || name[0] == '.') return shown + " must not start with '" + name[0] + "'";
  for (const char c : name) {
    const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
    if (!allowed) return shown + " may only contain letters, digits, '.', '_' and '-'";
  }
  return {};
}

std::optional<std::uint64_t> scaled(std::string_view digits, std::uint64_t factor) {
  const auto number = parse_unsigned(digits);
  if (!number || *number > UINT64_MAX / factor) return std::nullopt;
  return *number * factor;
}

bool ends_with(std::string_view text, std::string_view end) {
  return text.size() >= end.size() && text.substr(text.size() - end.size()) == end;
}

std::size_t edit_distance(std::string_view a, std::string_view b) {
  std::vector<std::size_t> row(b.size() + 1);
  for (std::size_t j = 0; j <= b.size(); ++j) row[j] = j;
  for (std::size_t i = 1; i <= a.size(); ++i) {
    std::size_t diagonal = row[0];
    row[0] = i;
    for (std::size_t j = 1; j <= b.size(); ++j) {
      const std::size_t change = diagonal + (a[i - 1] == b[j - 1] ? 0 : 1);
      diagonal = row[j];
      row[j] = std::min({change, row[j] + 1, row[j - 1] + 1});
    }
  }
  return row[b.size()];
}

}  // namespace

std::optional<std::size_t> find_invalid_utf8(std::string_view text) {
  std::size_t position = 0;
  while (position < text.size()) {
    const std::size_t length = utf8_sequence(text.substr(position, 4));
    if (length == 0) return position;
    position += length;
  }
  return std::nullopt;
}

std::string check_environment_name(std::string_view name) {
  return check_simple_name("environment name", name, kMaxEnvironmentName);
}

std::string check_key_name(std::string_view name) { return check_simple_name("key name", name, kMaxKeyName); }

std::string check_setting_name(std::string_view name) {
  if (name.empty()) return "setting name is empty";
  const std::string shown = "setting name '" + printable(name.substr(0, 64)) + (name.size() > 64 ? "..." : "") + "'";
  if (name.size() > kMaxSettingName) {
    return shown + " has " + std::to_string(name.size()) + " bytes, " + std::to_string(kMaxSettingName) + " are allowed";
  }
  if (const auto bad = find_invalid_utf8(name)) return shown + " " + invalid_utf8_message(*bad);
  if (name.front() == ' ' || name.back() == ' ') return shown + " must not start or end with a space";
  for (std::size_t i = 0; i < name.size();) {
    const std::size_t length = utf8_sequence(name.substr(i, 4));
    if (is_control(name.substr(i, length))) return shown + " contains a control character";
    i += length;
  }
  return {};
}

std::string check_plain_text(std::string_view what, std::string_view text, std::size_t limit) {
  const std::string start(what);
  if (text.size() > limit) {
    return start + " has " + std::to_string(text.size()) + " bytes, " + std::to_string(limit) + " are allowed";
  }
  if (const auto bad = find_invalid_utf8(text)) return start + " " + invalid_utf8_message(*bad);
  if (printable(text) != text) return start + " contains a control character";
  return {};
}

std::string check_value_text(std::string_view value) {
  if (value.size() > kMaxValue) {
    return "has " + std::to_string(value.size()) + " bytes, " + std::to_string(kMaxValue) + " are allowed";
  }
  const std::size_t zero = value.find('\0');
  const auto bad = find_invalid_utf8(value);
  if (bad && *bad < zero) return invalid_utf8_message(*bad);
  if (zero != std::string_view::npos) return "contains the byte 0 as byte " + std::to_string(zero + 1);
  return {};
}

std::string printable(std::string_view text) {
  std::string result;
  result.reserve(text.size());
  const auto escape = [&](unsigned char byte) {
    char buffer[8];
    std::snprintf(buffer, sizeof buffer, "\\x%02x", byte);
    result += buffer;
  };
  for (std::size_t i = 0; i < text.size();) {
    const std::size_t length = utf8_sequence(text.substr(i, 4));
    const char c = text[i];
    if (length == 0) {
      escape(static_cast<unsigned char>(c));
      ++i;
      continue;
    }
    if (c == '\n') {
      result += "\\n";
    } else if (c == '\t') {
      result += "\\t";
    } else if (c == '\r') {
      result += "\\r";
    } else if (is_control(text.substr(i, length))) {
      escape(static_cast<unsigned char>(text[i + length - 1]));
    } else {
      result.append(text.substr(i, length));
    }
    i += length;
  }
  return result;
}

Glob::Glob(std::string_view pattern) {
  steps_ = pattern.size() - static_cast<std::size_t>(std::count(pattern.begin(), pattern.end(), '*'));
  words_ = steps_ / 64 + 1;
  takes_.resize(256 * words_);
  stays_.resize(words_);
  rests_.resize(words_);
  const auto put = [](std::uint64_t* set, std::size_t i) { set[i / 64] |= std::uint64_t{1} << (i % 64); };
  std::size_t step = 0;
  for (const char c : pattern) {
    if (c == '*') {
      put(stays_.data(), step);
      continue;
    }
    if (c == '?') {
      for (std::size_t byte = 0; byte < 256; ++byte) {
        if ((byte & 0xC0) != 0x80) put(&takes_[byte * words_], step);
      }
      put(rests_.data(), step + 1);
    } else {
      put(&takes_[static_cast<unsigned char>(c) * words_], step);
    }
    ++step;
  }
}

bool Glob::matches(std::string_view text) const {
  if (steps_ > text.size()) return false;
  std::array<std::uint64_t, 8> few{};
  Set many;
  std::uint64_t* state = few.data();
  if (words_ > few.size()) {
    many.resize(words_);
    state = many.data();
  }
  state[0] = 1;
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);
    const std::uint64_t* const takes = &takes_[byte * words_];
    const bool rest = (byte & 0xC0) == 0x80;
    std::uint64_t carry = 0;
    std::uint64_t any = 0;
    for (std::size_t i = 0; i < words_; ++i) {
      const std::uint64_t taken = state[i] & takes[i];
      const std::uint64_t kept = state[i] & (rest ? stays_[i] | rests_[i] : stays_[i]);
      state[i] = taken << 1 | carry | kept;
      carry = taken >> 63;
      any |= state[i];
    }
    if (any == 0) return false;
  }
  return (state[steps_ / 64] >> (steps_ % 64) & 1) != 0;
}

std::string_view trim(std::string_view text) {
  constexpr std::string_view blank = " \t\r";
  const std::size_t first = text.find_first_not_of(blank);
  if (first == std::string_view::npos) return {};
  return text.substr(first, text.find_last_not_of(blank) - first + 1);
}

bool starts_with(std::string_view text, std::string_view prefix) { return text.substr(0, prefix.size()) == prefix; }

std::optional<std::uint64_t> parse_unsigned(std::string_view text) {
  if (text.empty()) return std::nullopt;
  std::uint64_t number = 0;
  for (const char c : text) {
    if (c < '0' || c > '9') return std::nullopt;
    const auto digit = static_cast<std::uint64_t>(c - '0');
    if (number > (UINT64_MAX - digit) / 10) return std::nullopt;
    number = number * 10 + digit;
  }
  return number;
}

std::optional<std::uint64_t> parse_size(std::string_view text) {
  if (text.empty()) return std::nullopt;
  const std::string_view digits = text.substr(0, text.size() - 1);
  switch (text.back()) {
    case 'K': return scaled(digits, std::uint64_t{1} << 10);
    case 'M': return scaled(digits, std::uint64_t{1} << 20);
    case 'G': return scaled(digits, std::uint64_t{1} << 30);
    default: return parse_unsigned(text);
  }
}

std::optional<std::uint64_t> parse_milliseconds(std::string_view text) {
  if (ends_with(text, "ms")) return scaled(text.substr(0, text.size() - 2), 1);
  if (ends_with(text, "s")) return scaled(text.substr(0, text.size() - 1), 1000);
  if (ends_with(text, "m")) return scaled(text.substr(0, text.size() - 1), 60 * 1000);
  if (ends_with(text, "h")) return scaled(text.substr(0, text.size() - 1), 60 * 60 * 1000);
  return std::nullopt;
}

std::string to_hex(std::string_view bytes) {
  constexpr char digits[] = "0123456789abcdef";
  std::string result;
  result.reserve(bytes.size() * 2);
  for (const char c : bytes) {
    result += digits[static_cast<unsigned char>(c) >> 4];
    result += digits[static_cast<unsigned char>(c) & 15];
  }
  return result;
}

std::optional<std::string> from_hex(std::string_view text) {
  if (text.size() % 2 != 0) return std::nullopt;
  const auto digit = [](char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  std::string result;
  result.reserve(text.size() / 2);
  for (std::size_t i = 0; i < text.size(); i += 2) {
    const int high = digit(text[i]);
    const int low = digit(text[i + 1]);
    if (high < 0 || low < 0) return std::nullopt;
    result += static_cast<char>(high * 16 + low);
  }
  return result;
}

std::string closest(std::string_view word, const std::vector<std::string>& candidates) {
  if (word.size() > 64) return {};
  std::string best;
  std::size_t best_distance = word.size() / 3 + 2;
  for (const std::string& candidate : candidates) {
    const std::size_t distance = edit_distance(word, candidate);
    if (distance < best_distance) {
      best_distance = distance;
      best = candidate;
    }
  }
  return best;
}

std::string format_time(std::int64_t unix_milliseconds, bool local) {
  const std::int64_t whole = unix_milliseconds >= 0 ? unix_milliseconds / 1000 : -((999 - unix_milliseconds) / 1000);
  const auto seconds = static_cast<std::time_t>(whole);
  std::tm parts{};
  if ((local ? localtime_r(&seconds, &parts) : gmtime_r(&seconds, &parts)) == nullptr) return "unknown";
  char buffer[80];
  const std::size_t length = std::strftime(buffer, sizeof buffer, "%Y-%m-%dT%H:%M:%S", &parts);
  std::string result(buffer, length);
  if (!local) return result + "Z";
  const long offset = parts.tm_gmtoff / 60;
  std::snprintf(buffer, sizeof buffer, "%c%02ld:%02ld", offset < 0 ? '-' : '+', std::labs(offset) / 60, std::labs(offset) % 60);
  return result + buffer;
}

std::string format_duration(std::int64_t milliseconds) {
  if (milliseconds < 0) milliseconds = 0;
  if (milliseconds < 1000) return std::to_string(milliseconds) + "ms";
  const std::int64_t seconds = milliseconds / 1000;
  if (seconds < 60) return std::to_string(seconds) + "s";
  if (seconds < 3600) return std::to_string(seconds / 60) + "m" + std::to_string(seconds % 60) + "s";
  if (seconds < 86400) return std::to_string(seconds / 3600) + "h" + std::to_string(seconds / 60 % 60) + "m";
  return std::to_string(seconds / 86400) + "d" + std::to_string(seconds / 3600 % 24) + "h";
}

}  // namespace vitefa
