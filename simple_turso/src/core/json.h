// Strict JSON (RFC 8259). A document keeps its text and only a small table of places, so it needs little memory and can tell
// line and column of everything it contains.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "lanthorn/error.h"

namespace lanthorn::json {

constexpr int kDeepest = 200;

enum class Type { null, boolean, number, string, array, object };
const char* name_of(Type type);

class Document;

// A value inside a document, which must live longer.
class Value {
 public:
  Value() = default;
  Type type() const;
  bool is(Type wanted) const { return type() == wanted; }

  // The following functions expect the right type.
  bool boolean() const;
  double number() const;
  std::string string() const;

  // Elements of an array or members of an object, in the order of the text.
  class Iterator {
   public:
    Iterator(const Document* document, std::uint32_t node, bool members) : document_(document), node_(node), members_(members) {}
    Value operator*() const { return Value(document_, members_ ? node_ + 1 : node_); }
    std::string key() const;     // only for members
    std::string where() const;   // place of the key
    Iterator& operator++();
    bool operator!=(const Iterator& other) const { return node_ != other.node_; }

   private:
    const Document* document_;
    std::uint32_t node_;
    bool members_;
  };
  Iterator begin() const;
  Iterator end() const;
  std::size_t size() const;
  bool find(std::string_view key, Value* result) const;

  // "line 3, column 14"
  std::string where() const;

 private:
  friend class Document;
  Value(const Document* document, std::uint32_t node) : document_(document), node_(node) {}
  const Document* document_ = nullptr;
  std::uint32_t node_ = 0;
};

class Document {
 public:
  // Throws Error with line and column. `name` begins every message.
  Document(std::string text, const std::string& name);
  Document(const Document&) = delete;
  Document& operator=(const Document&) = delete;
  Value root() const { return {this, 0}; }

 private:
  friend class Value;
  friend class Value::Iterator;
  // Values follow each other in the order of the text; the key of a member is the node before its value.
  struct Node {
    std::uint32_t offset;  // of the first character
    std::uint32_t next;    // the first node behind this one and everything in it
  };
  std::string where(std::uint32_t offset) const;

  std::string text_;
  std::vector<Node> nodes_;
};

// Writes JSON with an indentation of two spaces. Short arrays and objects can be kept on one line.
class Writer {
 public:
  void begin_object(bool one_line = false) { begin('{', one_line); }
  void end_object() { end('}'); }
  void begin_array(bool one_line = false) { begin('[', one_line); }
  void end_array() { end(']'); }
  void key(std::string_view name);
  void value(std::string_view text);
  void value(const char* text) { value(std::string_view(text)); }
  void value(bool flag) { raw(flag ? "true" : "false"); }
  void null() { raw("null"); }
  // The shortest text that gives the same number again. Not finite numbers are refused with Error.
  void value(float number);
  void value(double number);
  void value(std::int64_t number) { raw(std::to_string(number)); }
  void value(std::uint32_t number) { raw(std::to_string(number)); }
  void value(int number) { raw(std::to_string(number)); }
  // The finished text; the writer is empty afterwards.
  std::string take();

 private:
  struct Level {
    bool one_line;
    bool first = true;
  };
  void begin(char bracket, bool one_line);
  void end(char bracket);
  void separate();
  void raw(std::string_view text);
  void quoted(std::string_view text);

  std::string text_;
  std::vector<Level> levels_;
  bool after_key_ = false;
};

// True for well-formed UTF-8 without characters that Unicode excludes.
bool valid_utf8(std::string_view text);

}  // namespace lanthorn::json
