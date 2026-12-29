#include "json.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>

namespace lanthorn::json {
namespace {

bool blank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
bool digit(char c) { return c >= '0' && c <= '9'; }

int hex(char c) {
  if (digit(c)) return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Length of the character that starts at `at`, or 0 if it is not well-formed.
std::size_t utf8_length(std::string_view text, std::size_t at) {
  const auto byte = [&](std::size_t i) { return i < text.size() ? static_cast<unsigned char>(text[i]) : 0U; };
  const unsigned first = byte(at);
  if (first < 0x80) return 1;
  const auto follows = [&](std::size_t i, unsigned low = 0x80, unsigned high = 0xBF) { return byte(i) >= low && byte(i) <= high; };
  if (first >= 0xC2 && first <= 0xDF) return follows(at + 1) ? 2 : 0;
  if (first >= 0xE0 && first <= 0xEF) {
    const bool good = follows(at + 1, first == 0xE0 ? 0xA0 : 0x80, first == 0xED ? 0x9F : 0xBF) && follows(at + 2);
    return good ? 3 : 0;
  }
  if (first >= 0xF0 && first <= 0xF4) {
    const bool good = follows(at + 1, first == 0xF0 ? 0x90 : 0x80, first == 0xF4 ? 0x8F : 0xBF) && follows(at + 2) && follows(at + 3);
    return good ? 4 : 0;
  }
  return 0;
}

void append_utf8(std::string& text, std::uint32_t code) {
  const auto put = [&](std::uint32_t byte) { text += static_cast<char>(byte); };
  if (code < 0x80) {
    put(code);
  } else if (code < 0x800) {
    put(0xC0 | code >> 6U);
    put(0x80 | (code & 0x3FU));
  } else if (code < 0x10000) {
    put(0xE0 | code >> 12U);
    put(0x80 | (code >> 6U & 0x3FU));
    put(0x80 | (code & 0x3FU));
  } else {
    put(0xF0 | code >> 18U);
    put(0x80 | (code >> 12U & 0x3FU));
    put(0x80 | (code >> 6U & 0x3FU));
    put(0x80 | (code & 0x3FU));
  }
}

std::uint32_t four_digits(std::string_view text, std::size_t at) {
  std::uint32_t code = 0;
  for (std::size_t i = 0; i < 4; ++i) code = code << 4U | static_cast<std::uint32_t>(hex(text[at + i]));
  return code;
}

// Reads the string whose opening quote is at `at`; the text was checked before.
std::string decode_string(std::string_view text, std::size_t at) {
  std::string result;
  for (++at; text[at] != '"'; ++at) {
    if (text[at] != '\\') {
      result += text[at];
      continue;
    }
    ++at;
    switch (text[at]) {
      case 'b': result += '\b'; break;
      case 'f': result += '\f'; break;
      case 'n': result += '\n'; break;
      case 'r': result += '\r'; break;
      case 't': result += '\t'; break;
      case 'u': {
        std::uint32_t code = four_digits(text, at + 1);
        at += 4;
        if (code >= 0xD800 && code < 0xDC00) {
          code = 0x10000 + ((code - 0xD800) << 10U) + (four_digits(text, at + 3) - 0xDC00);
          at += 6;
        }
        append_utf8(result, code);
        break;
      }
      default: result += text[at];
    }
  }
  return result;
}

// Checks the grammar and fills the table. Uses no recursion.
class Parser {
 public:
  struct Problem {
    std::size_t offset;
    std::string text;
  };
  explicit Parser(std::string_view text) : text_(text) {}

  template <typename Node>
  void run(std::vector<Node>& nodes) {
    struct Open {
      std::uint32_t node;
      bool object;
      std::vector<std::string_view> keys;  // as written, for the search for doubles
    };
    std::vector<Open> open;
    bool value_allowed = true;
    skip();
    while (true) {
      if (value_allowed) {
        const auto node = static_cast<std::uint32_t>(nodes.size());
        nodes.push_back({static_cast<std::uint32_t>(at_), node + 1});
        const char c = peek();
        if (c == '{' || c == '[') {
          if (open.size() == static_cast<std::size_t>(kDeepest)) fail("nested deeper than " + std::to_string(kDeepest) + " levels");
          ++at_;
          open.push_back({node, c == '{', {}});
          skip();
          if (peek() == (c == '{' ? '}' : ']')) {
            value_allowed = false;
          } else {
            if (c == '{') key(nodes, open.back().keys);
            continue;
          }
        } else {
          scalar(c);
        }
        value_allowed = false;
      }
      skip();
      if (open.empty()) {
        if (at_ != text_.size()) fail("text after the end of the document");
        return;
      }
      Open& level = open.back();
      const char c = peek();
      if (c == (level.object ? '}' : ']')) {
        ++at_;
        no_doubles(level.keys);
        nodes[level.node].next = static_cast<std::uint32_t>(nodes.size());
        open.pop_back();
        continue;
      }
      if (c != ',') fail(std::string("expected ',' or '") + (level.object ? '}' : ']') + "'");
      ++at_;
      skip();
      if (level.object) key(nodes, level.keys);
      value_allowed = true;
    }
  }

 private:
  [[noreturn]] void fail(const std::string& text) const { fail_at(at_, text); }
  [[noreturn]] void fail_at(std::size_t offset, const std::string& text) const {
    throw Problem{offset, offset >= text_.size() ? "the text ends too early, " + text : text};
  }
  char peek() const { return at_ < text_.size() ? text_[at_] : '\0'; }
  void skip() {
    while (at_ < text_.size() && blank(text_[at_])) ++at_;
  }

  template <typename Node>
  void key(std::vector<Node>& nodes, std::vector<std::string_view>& keys) {
    if (peek() != '"') fail("expected a name in quotes");
    const std::size_t begin = at_;
    const auto node = static_cast<std::uint32_t>(nodes.size());
    nodes.push_back({static_cast<std::uint32_t>(at_), node + 1});
    string();
    keys.push_back(text_.substr(begin, at_ - begin));
    skip();
    if (peek() != ':') fail("expected ':'");
    ++at_;
    skip();
  }

  void no_doubles(std::vector<std::string_view>& keys) const {
    const auto offset = [&](std::string_view key) { return static_cast<std::size_t>(key.data() - text_.data()); };
    const bool plain = std::none_of(keys.begin(), keys.end(), [](std::string_view key) { return key.find('\\') != std::string_view::npos; });
    if (plain) {
      std::stable_sort(keys.begin(), keys.end());
      const auto twice = std::adjacent_find(keys.begin(), keys.end());
      if (twice != keys.end()) fail_at(offset(twice[1]), "the name " + std::string(twice[1].substr(0, 60)) + " appears twice");
      return;
    }
    std::vector<std::pair<std::string, std::size_t>> decoded;
    decoded.reserve(keys.size());
    for (const std::string_view key : keys) decoded.emplace_back(decode_string(key, 0), offset(key));
    std::sort(decoded.begin(), decoded.end());
    for (std::size_t i = 1; i < decoded.size(); ++i) {
      if (decoded[i].first == decoded[i - 1].first) fail_at(decoded[i].second, "a name appears twice");
    }
  }

  void scalar(char c) {
    if (c == '"') {
      string();
    } else if (c == '-' || digit(c)) {
      number();
    } else if (!word("true") && !word("false") && !word("null")) {
      fail("expected a value");
    }
  }
  bool word(std::string_view wanted) {
    if (text_.substr(at_, wanted.size()) != wanted) return false;
    at_ += wanted.size();
    return true;
  }
  void digits() {
    if (!digit(peek())) fail("expected a digit");
    while (digit(peek())) ++at_;
  }
  void number() {
    const std::size_t begin = at_;
    if (peek() == '-') ++at_;
    if (peek() == '0') {
      ++at_;
      if (digit(peek())) fail("a number must not begin with 0");
    } else {
      digits();
    }
    if (peek() == '.') {
      ++at_;
      digits();
    }
    if (peek() == 'e' || peek() == 'E') {
      ++at_;
      if (peek() == '+' || peek() == '-') ++at_;
      digits();
    }
    double value = 0;
    const auto result = std::from_chars(text_.data() + begin, text_.data() + at_, value);
    // Numbers that are too small become 0; from_chars reports both cases alike.
    if (result.ec == std::errc::result_out_of_range && !too_small(begin)) fail_at(begin, "the number is too large");
  }
  // Tells numbers near 0 from gigantic ones by the place of the first digit that is not 0.
  bool too_small(std::size_t begin) const {
    long place = 0;
    bool seen = false;
    bool point = false;
    std::size_t i = begin + (text_[begin] == '-' ? 1U : 0U);
    for (; i < at_ && (digit(text_[i]) || text_[i] == '.'); ++i) {
      if (text_[i] == '.') {
        point = true;
      } else if (point) {
        if (!seen) --place;
        seen = seen || text_[i] != '0';
      } else {
        seen = seen || text_[i] != '0';
        if (seen) ++place;
      }
    }
    if (!seen) return true;
    if (i < at_) {
      ++i;
      const bool negative = text_[i] == '-';
      if (text_[i] == '-' || text_[i] == '+') ++i;
      long exponent = 0;
      for (; i < at_; ++i) exponent = std::min(1000000000L, exponent * 10 + (text_[i] - '0'));
      place += negative ? -exponent : exponent;
    }
    return place < 0;
  }

  void string() {
    ++at_;
    while (true) {
      if (at_ >= text_.size()) fail("the quote at the end of a string is missing");
      const char c = text_[at_];
      if (c == '"') {
        ++at_;
        return;
      }
      if (static_cast<unsigned char>(c) < 0x20) fail("control characters in a string must be written with \\u");
      if (c == '\\') {
        escape();
        continue;
      }
      const std::size_t size = utf8_length(text_, at_);
      if (size == 0) fail("the text is not UTF-8");
      at_ += size;
    }
  }
  std::uint32_t code_unit() {
    for (std::size_t i = 0; i < 4; ++i) {
      if (at_ + i >= text_.size() || hex(text_[at_ + i]) < 0) fail("\\u needs four hexadecimal digits");
    }
    const std::uint32_t code = four_digits(text_, at_);
    at_ += 4;
    return code;
  }
  void escape() {
    const std::size_t begin = at_;
    ++at_;
    const char c = peek();
    if (std::string_view("\"\\/bfnrt").find(c) != std::string_view::npos && c != '\0') {
      ++at_;
      return;
    }
    if (c != 'u') fail_at(begin, "unknown escape in a string");
    ++at_;
    const std::uint32_t code = code_unit();
    if (code >= 0xDC00 && code < 0xE000) fail_at(begin, "half of a surrogate pair");
    if (code < 0xD800 || code >= 0xDC00) return;
    if (text_.substr(at_, 2) != "\\u") fail_at(begin, "half of a surrogate pair");
    at_ += 2;
    const std::uint32_t second = code_unit();
    if (second < 0xDC00 || second >= 0xE000) fail_at(begin, "half of a surrogate pair");
  }

  std::string_view text_;
  std::size_t at_ = 0;
};

}  // namespace

const char* name_of(Type type) {
  switch (type) {
    case Type::null: return "null";
    case Type::boolean: return "true or false";
    case Type::number: return "a number";
    case Type::string: return "a text";
    case Type::array: return "a list";
    case Type::object: return "an object";
  }
  return "";
}

bool valid_utf8(std::string_view text) {
  for (std::size_t i = 0; i < text.size();) {
    const std::size_t size = utf8_length(text, i);
    if (size == 0) return false;
    i += size;
  }
  return true;
}

Document::Document(std::string text, const std::string& name) : text_(std::move(text)) {
  if (text_.size() >= std::numeric_limits<std::uint32_t>::max()) throw Error(name + ": more than 4 GB of text");
  // Every value but the first has one of these characters before it, so memory is taken only once and never too much.
  nodes_.reserve(static_cast<std::size_t>(std::count_if(text_.begin(), text_.end(), [](char c) { return c == ',' || c == ':' || c == '[' || c == '{'; })) + 1);
  try {
    Parser(text_).run(nodes_);
  } catch (const Parser::Problem& problem) {
    throw Error(name + ": " + where(static_cast<std::uint32_t>(problem.offset)) + ": " + problem.text);
  }
}

std::string Document::where(std::uint32_t offset) const {
  const auto end = text_.begin() + offset;
  const auto line = std::count(text_.begin(), end, '\n') + 1;
  const std::size_t start = offset == 0 ? std::string::npos : text_.rfind('\n', offset - 1);
  const std::size_t column = start == std::string::npos ? offset + 1 : offset - start;
  return "line " + std::to_string(line) + ", column " + std::to_string(column);
}

Type Value::type() const {
  switch (document_->text_[document_->nodes_[node_].offset]) {
    case 'n': return Type::null;
    case 't':
    case 'f': return Type::boolean;
    case '"': return Type::string;
    case '[': return Type::array;
    case '{': return Type::object;
    default: return Type::number;
  }
}

bool Value::boolean() const { return document_->text_[document_->nodes_[node_].offset] == 't'; }

double Value::number() const {
  const std::string& text = document_->text_;
  double value = 0;
  std::from_chars(text.data() + document_->nodes_[node_].offset, text.data() + text.size(), value);
  return value;
}

std::string Value::string() const { return decode_string(document_->text_, document_->nodes_[node_].offset); }

Value::Iterator Value::begin() const { return {document_, node_ + 1, is(Type::object)}; }
Value::Iterator Value::end() const { return {document_, document_->nodes_[node_].next, is(Type::object)}; }

std::size_t Value::size() const {
  std::size_t count = 0;
  for (Iterator i = begin(); i != end(); ++i) ++count;
  return count;
}

bool Value::find(std::string_view key, Value* result) const {
  for (Iterator i = begin(); i != end(); ++i) {
    if (i.key() == key) {
      *result = *i;
      return true;
    }
  }
  return false;
}

std::string Value::where() const { return document_->where(document_->nodes_[node_].offset); }

std::string Value::Iterator::key() const { return decode_string(document_->text_, document_->nodes_[node_].offset); }
std::string Value::Iterator::where() const { return document_->where(document_->nodes_[node_].offset); }
Value::Iterator& Value::Iterator::operator++() {
  node_ = document_->nodes_[members_ ? node_ + 1 : node_].next;
  return *this;
}

void Writer::separate() {
  if (after_key_) {
    after_key_ = false;
    return;
  }
  if (levels_.empty()) return;
  Level& level = levels_.back();
  if (!level.first) text_ += level.one_line ? ", " : ",";
  if (!level.one_line) {
    text_ += '\n';
    text_.append(levels_.size() * 2, ' ');
  } else if (level.first && text_.back() == '{') {
    text_ += ' ';
  }
  level.first = false;
}

void Writer::begin(char bracket, bool one_line) {
  separate();
  text_ += bracket;
  levels_.push_back({one_line || (!levels_.empty() && levels_.back().one_line)});
}

void Writer::end(char bracket) {
  const Level level = levels_.back();
  levels_.pop_back();
  if (!level.first) {
    if (!level.one_line) {
      text_ += '\n';
      text_.append(levels_.size() * 2, ' ');
    } else if (bracket == '}') {
      text_ += ' ';
    }
  }
  text_ += bracket;
}

void Writer::key(std::string_view name) {
  separate();
  quoted(name);
  text_ += ": ";
  after_key_ = true;
}

void Writer::raw(std::string_view text) {
  separate();
  text_ += text;
}

void Writer::value(std::string_view text) {
  separate();
  quoted(text);
}

namespace {
template <typename Number>
std::string shortest(Number number) {
  if (!std::isfinite(number)) throw Error("a number that is not finite cannot be saved");
  char buffer[64];
  const auto result = std::to_chars(buffer, buffer + sizeof buffer, number);
  return {buffer, result.ptr};
}
}  // namespace

void Writer::value(float number) { raw(shortest(number)); }
void Writer::value(double number) { raw(shortest(number)); }

void Writer::quoted(std::string_view text) {
  if (!valid_utf8(text)) throw Error("a text that is not UTF-8 cannot be saved");
  text_ += '"';
  for (const char c : text) {
    if (c == '"' || c == '\\') {
      text_ += '\\';
      text_ += c;
    } else if (c == '\n') {
      text_ += "\\n";
    } else if (c == '\t') {
      text_ += "\\t";
    } else if (static_cast<unsigned char>(c) < 0x20) {
      const char* const digits = "0123456789abcdef";
      text_ += "\\u00";
      text_ += digits[static_cast<unsigned char>(c) >> 4U];
      text_ += digits[static_cast<unsigned char>(c) & 15U];
    } else {
      text_ += c;
    }
  }
  text_ += '"';
}

std::string Writer::take() {
  std::string result = std::move(text_);
  result += '\n';
  *this = Writer();
  return result;
}

}  // namespace lanthorn::json
