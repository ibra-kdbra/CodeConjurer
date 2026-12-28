// A strict reader for JSON (RFC 8259), so that the tests do not rely on the code that writes it.
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace testing_support {

struct Json {
    enum class Kind { Null, True, False, Number, String, Array, Object };
    Kind kind = Kind::Null;
    std::string text;  // of a string: its contents; of a number: as written
    std::vector<Json> elements;
    std::map<std::string, Json> members;

    // The member, or an empty value if there is none.
    const Json& operator[](const std::string& name) const;
};

// Throws std::runtime_error if the text is not exactly one value. Double names in an object are an error, too.
Json parseJson(std::string_view text);

}  // namespace testing_support
