// What was found at a place, before it is written as text or JSON.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace calltrace {

struct Value {
    enum class Kind {
        Number,        // text is the number; exactInJson tells whether JSON can hold it
        Character,     // text is the number, quoted the character with its quotation marks, if it can be shown
        Boolean,       // text is true or false
        Word,          // enumerators, bool(7), names
        Text,          // text holds the bytes, or UTF-8 for wide characters
        Pointer,       // address, and what was found there
        Record,        // fields
        Union,         // fields
        List,          // elements
        OptimizedOut,  // the compiler did not keep it
        Unreadable,
        Cut,           // a limit was reached
        Unknown,       // the debug information does not describe it
    };
    enum class Target { Null, NotShown, Shown, Unreadable, Cut };

    Kind kind = Kind::Unknown;
    std::string text;
    std::string quoted;
    std::string prefix;  // L, u or U of a wide text
    bool exactInJson = false;
    bool truncated = false;    // more elements or characters follow
    bool endUnreadable = false;  // the text leads into memory that cannot be read
    std::optional<std::uint64_t> total;  // number of elements of a container
    std::uint64_t address = 0;
    Target target = Target::NotShown;
    std::string symbol;  // name of the function a pointer leads to
    std::vector<std::pair<std::string, Value>> fields;
    std::vector<Value> elements;  // of a list; for a pointer: the value behind it

    static Value note(Kind kind) {
        Value value;
        value.kind = kind;
        return value;
    }
    static Value word(std::string text) {
        Value value;
        value.kind = Kind::Word;
        value.text = std::move(text);
        return value;
    }
};

std::string toText(const Value& value);
std::string toJson(const Value& value);
std::string hexAddress(std::uint64_t address);

}  // namespace calltrace
