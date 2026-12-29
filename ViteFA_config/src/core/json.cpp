#include "core/json.h"

#include <cstdint>
#include <cstdio>
#include <unordered_set>

#include "core/text.h"

namespace vitefa {
namespace {

void append_utf8(std::string& out, std::uint32_t code) {
  if (code < 0x80) {
    out += static_cast<char>(code);
  } else if (code < 0x800) {
    out += static_cast<char>(0xC0 | (code >> 6));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else if (code < 0x10000) {
    out += static_cast<char>(0xE0 | (code >> 12));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (code >> 18));
    out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  }
}

// Recursive descent. With a null result the text is only checked and nothing is kept.
class Parser {
 public:
  explicit Parser(std::string_view text) : text_(text) {}

  JsonError run(JsonOuter outer, JsonValue* result) {
    if (const auto bad = find_invalid_utf8(text_)) {
      position_ = *bad;
      fail("not valid UTF-8");
      return error_;
    }
    skip_blank();
    if (outer == JsonOuter::array && peek() != '[') {
      fail("expected '['");
    } else if (outer == JsonOuter::object && peek() != '{') {
      fail("expected '{'");
    } else if (value(result, 0)) {
      skip_blank();
      if (position_ != text_.size()) fail("unexpected text after the value");
    }
    return error_;
  }

 private:
  static constexpr int kEnd = -1;

  int peek() const { return position_ < text_.size() ? static_cast<unsigned char>(text_[position_]) : kEnd; }

  void skip_blank() {
    while (position_ < text_.size()) {
      const char c = text_[position_];
      if (c != ' ' && c != '\t' && c != '\n' && c != '\r') break;
      ++position_;
    }
  }

  bool fail(const std::string& text) {
    if (!error_.empty()) return false;
    error_.text = text;
    error_.line = 1;
    error_.column = 1;
    for (std::size_t i = 0; i < position_ && i < text_.size(); ++i) {
      if (text_[i] == '\n') {
        ++error_.line;
        error_.column = 1;
      } else if ((static_cast<unsigned char>(text_[i]) & 0xC0) != 0x80) {
        ++error_.column;
      }
    }
    return false;
  }

  bool value(JsonValue* result, int depth) {
    switch (peek()) {
      case '{': return object(result, depth + 1);
      case '[': return array(result, depth + 1);
      case '"':
        if (result) result->kind = JsonValue::Kind::string;
        return string(result ? &result->text : nullptr);
      case 't': return word("true", result, JsonValue::Kind::boolean, true);
      case 'f': return word("false", result, JsonValue::Kind::boolean, false);
      case 'n': return word("null", result, JsonValue::Kind::null, false);
      case kEnd: return fail("the text ends where a value was expected");
      default: return number(result);
    }
  }

  bool word(std::string_view expected, JsonValue* result, JsonValue::Kind kind, bool boolean) {
    if (text_.substr(position_, expected.size()) != expected) return fail("expected a value");
    position_ += expected.size();
    if (result) {
      result->kind = kind;
      result->boolean = boolean;
    }
    return true;
  }

  bool digits() {
    const std::size_t start = position_;
    while (peek() >= '0' && peek() <= '9') ++position_;
    return position_ != start;
  }

  bool number(JsonValue* result) {
    const std::size_t start = position_;
    if (peek() == '-') ++position_;
    if (peek() == '0') {
      ++position_;
      if (peek() >= '0' && peek() <= '9') return fail("a number must not start with 0");
    } else if (!digits()) {
      return fail(position_ == start ? "expected a value" : "expected a digit");
    }
    if (peek() == '.') {
      ++position_;
      if (!digits()) return fail("expected a digit after '.'");
    }
    if (peek() == 'e' || peek() == 'E') {
      ++position_;
      if (peek() == '+' || peek() == '-') ++position_;
      if (!digits()) return fail("expected a digit in the exponent");
    }
    if (result) {
      result->kind = JsonValue::Kind::number;
      result->text = std::string(text_.substr(start, position_ - start));
    }
    return true;
  }

  bool hex4(std::uint32_t& code) {
    code = 0;
    for (int i = 0; i < 4; ++i) {
      const int c = peek();
      std::uint32_t digit = 0;
      if (c >= '0' && c <= '9') {
        digit = static_cast<std::uint32_t>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        digit = static_cast<std::uint32_t>(c - 'a' + 10);
      } else if (c >= 'A' && c <= 'F') {
        digit = static_cast<std::uint32_t>(c - 'A' + 10);
      } else {
        return fail("expected four hexadecimal digits after \\u");
      }
      code = code * 16 + digit;
      ++position_;
    }
    return true;
  }

  bool escape(std::string* out) {
    const std::size_t start = position_;
    ++position_;  // the backslash
    const int c = peek();
    constexpr std::string_view names = "\"\\/bfnrt";
    constexpr std::string_view meanings = "\"\\/\b\f\n\r\t";
    if (c != kEnd && names.find(static_cast<char>(c)) != std::string_view::npos) {
      ++position_;
      if (out) *out += meanings[names.find(static_cast<char>(c))];
      return true;
    }
    if (c != 'u') return fail("unknown escape sequence");
    ++position_;
    std::uint32_t code = 0;
    if (!hex4(code)) return false;
    if (code >= 0xDC00 && code <= 0xDFFF) {
      position_ = start;
      return fail("second half of a surrogate pair without the first");
    }
    if (code >= 0xD800 && code <= 0xDBFF) {
      std::uint32_t low = 0;
      if (text_.substr(position_, 2) != "\\u") {
        position_ = start;
        return fail("first half of a surrogate pair without the second");
      }
      position_ += 2;
      if (!hex4(low)) return false;
      if (low < 0xDC00 || low > 0xDFFF) {
        position_ = start;
        return fail("first half of a surrogate pair without the second");
      }
      code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
    }
    if (out) append_utf8(*out, code);
    return true;
  }

  bool string(std::string* out) {
    ++position_;  // the quote
    while (true) {
      const int c = peek();
      if (c == kEnd) return fail("the text ends inside a string");
      if (c < 0x20) return fail("control character inside a string");
      if (c == '\\') {
        if (!escape(out)) return false;
        continue;
      }
      ++position_;
      if (c == '"') return true;
      if (out) *out += static_cast<char>(c);
    }
  }

  bool array(JsonValue* result, int depth) {
    if (depth > kMaxJsonDepth) return fail("nested deeper than " + std::to_string(kMaxJsonDepth) + " levels");
    if (result) result->kind = JsonValue::Kind::array;
    ++position_;
    skip_blank();
    if (peek() == ']') {
      ++position_;
      return true;
    }
    while (true) {
      skip_blank();
      JsonValue* item = nullptr;
      if (result) item = &result->items.emplace_back();
      if (!value(item, depth)) return false;
      skip_blank();
      if (peek() == ']') {
        ++position_;
        return true;
      }
      if (peek() != ',') return fail("expected ',' or ']'");
      ++position_;
    }
  }

  bool object(JsonValue* result, int depth) {
    if (depth > kMaxJsonDepth) return fail("nested deeper than " + std::to_string(kMaxJsonDepth) + " levels");
    if (result) result->kind = JsonValue::Kind::object;
    ++position_;
    skip_blank();
    if (peek() == '}') {
      ++position_;
      return true;
    }
    std::unordered_set<std::string> seen;
    while (true) {
      skip_blank();
      const std::size_t start = position_;
      if (peek() != '"') return fail("expected a name in quotes");
      std::string name;
      if (!string(&name)) return false;
      if (!seen.insert(name).second) {
        position_ = start;
        return fail("name '" + printable(name) + "' appears twice");
      }
      skip_blank();
      if (peek() != ':') return fail("expected ':'");
      ++position_;
      skip_blank();
      JsonValue* member = nullptr;
      if (result) member = &result->members.emplace_back(name, JsonValue{}).second;
      if (!value(member, depth)) return false;
      skip_blank();
      if (peek() == '}') {
        ++position_;
        return true;
      }
      if (peek() != ',') return fail("expected ',' or '}'");
      ++position_;
    }
  }

  std::string_view text_;
  std::size_t position_ = 0;
  JsonError error_;
};

}  // namespace

std::string JsonError::message() const {
  return "line " + std::to_string(line) + ", column " + std::to_string(column) + ": " + text;
}

const JsonValue* JsonValue::find(std::string_view name) const {
  for (const auto& member : members) {
    if (member.first == name) return &member.second;
  }
  return nullptr;
}

JsonError check_json(std::string_view text, JsonOuter outer) { return Parser(text).run(outer, nullptr); }

JsonError parse_json(std::string_view text, JsonValue& result) {
  result = JsonValue{};
  return Parser(text).run(JsonOuter::any, &result);
}

std::string json_quote(std::string_view text) {
  std::string result = "\"";
  result.reserve(text.size() + 2);
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);
    if (c == '"' || c == '\\') {
      result += '\\';
      result += c;
    } else if (c == '\n') {
      result += "\\n";
    } else if (c == '\t') {
      result += "\\t";
    } else if (c == '\r') {
      result += "\\r";
    } else if (byte < 0x20 || byte == 0x7F) {
      char buffer[8];
      std::snprintf(buffer, sizeof buffer, "\\u%04x", byte);
      result += buffer;
    } else {
      result += c;
    }
  }
  return result + '"';
}

}  // namespace vitefa
