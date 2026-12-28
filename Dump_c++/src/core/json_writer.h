// Writing JSON without building the document in memory first.
#pragma once

#include <cstdint>
#include <ostream>
#include <string_view>
#include <vector>

namespace abidump {

/// Writes commas, line ends and indentation; the caller opens and closes in the right order.
class JsonWriter {
public:
    explicit JsonWriter(std::ostream& out) : out_(&out) {}

    void begin_object() { begin('{'); }
    void end_object() { end('}'); }
    void begin_array() { begin('['); }
    void end_array() { end(']'); }
    /// The name of the next value in an object.
    void key(std::string_view name);

    void text(std::string_view value);
    void number(std::int64_t value);
    void number(std::uint64_t value);
    void boolean(bool value);
    void null();
    /// `"0x1f40"`: 64 bits do not fit into the numbers of many JSON readers.
    void address(std::uint64_t value);

    template <typename Value>
    void member(std::string_view name, const Value& value) {
        key(name);
        put(value);
    }

private:
    void put(std::string_view value) { text(value); }
    void put(const char* value) { text(value); }
    void put(bool value) { boolean(value); }
    void put(std::int64_t value) { number(value); }
    void put(std::uint64_t value) { number(value); }

    void begin(char bracket);
    void end(char bracket);
    void before_value();
    void new_line();

    std::ostream* out_;
    std::vector<bool> has_members_;
    bool after_key_ = false;
};

}  // namespace abidump
