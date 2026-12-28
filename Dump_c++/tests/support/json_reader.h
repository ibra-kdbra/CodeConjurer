// A strict reader for JSON (RFC 8259), to check that what the program writes is valid and to look inside.
#pragma once

#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace abidump::test {

class Json {
public:
    enum class Kind { null, boolean, number, text, array, object };

    /// Throws std::runtime_error if the text is not exactly one JSON document in UTF-8.
    static Json parse(std::string_view text);

    Kind kind = Kind::null;
    bool boolean = false;
    double number = 0;
    std::string text;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> members;

    /// Throws if there is no such member.
    const Json& operator[](std::string_view name) const;
    const Json& operator[](std::size_t index) const { return items.at(index); }
    bool has(std::string_view name) const;
};

}  // namespace abidump::test
