#include "support.hpp"

#include <array>
#include <atomic>
#include <cmath>
#include <limits>

namespace test {

bool identical(const json::Value& left, const json::Value& right) {
    if (left.kind() != right.kind()) {
        return false;
    }
    if (left.is_floating()) {
        return bits(left.as<double>()) == bits(right.as<double>());
    }
    if (left.is_array()) {
        if (left.size() != right.size()) {
            return false;
        }
        for (std::size_t index = 0; index < left.size(); ++index) {
            if (!identical(left[index], right[index])) {
                return false;
            }
        }
        return true;
    }
    if (left.is_object()) {
        if (left.size() != right.size()) {
            return false;
        }
        auto other = right.as_object().begin();
        for (const auto& [name, value] : left.as_object()) {
            if (name != other->name() || !identical(value, other->value())) {
                return false;
            }
            ++other;
        }
        return true;
    }
    return left == right;
}

double Generator::finite_double() {
    for (;;) {
        const std::uint64_t pattern = random_();
        double number = 0;
        std::memcpy(&number, &pattern, sizeof number);
        if (std::isfinite(number)) {
            return number;
        }
    }
}

json::Value Generator::number() {
    static const std::array<json::Value, 16> special = {
        0,
        -1,
        std::numeric_limits<std::int32_t>::max(),
        std::numeric_limits<std::int32_t>::min(),
        std::numeric_limits<std::int64_t>::max(),
        std::numeric_limits<std::int64_t>::min(),
        std::numeric_limits<std::uint64_t>::max(),
        std::uint64_t{9007199254740993},
        0.0,
        -0.0,
        1.0,
        0.1,
        5e-324,
        std::numeric_limits<double>::max(),
        std::numeric_limits<double>::min(),
        100000000.5,
    };
    switch (below(5)) {
        case 0: return special[below(special.size())];
        case 1: return random_();
        case 2: return static_cast<std::int64_t>(random_());
        case 3: return static_cast<double>(static_cast<std::int64_t>(below(2000000)) - 1000000) / 64;
        default: return finite_double();
    }
}

std::string Generator::string() {
    static const std::array<std::string, 24> pieces = {
        "a",       "name",        "\"",          "\\",          "/",       "\n",          "\r\n",         "\t",
        "\b\f",    bytes("\0"),   "\x1F",        "\x7F",        "{[:,]}",  "\xC3\xBC",    "\xE2\x82\xAC", "\xF0\x9F\x98\x80",
        "\xC2\x80", "\xEF\xBF\xBF", "\xED\x9F\xBF", "\xEE\x80\x80", "<&>", "\xE2\x80\xA8", "\\u0041",      "~1",
    };
    std::string text;
    for (std::uint64_t count = below(6); count > 0; --count) {
        text += pieces[below(pieces.size())];
    }
    return text;
}

json::Value Generator::value(int depth) {
    switch (below(depth > 0 ? 8 : 5)) {
        case 0: return nullptr;
        case 1: return below(2) == 0;
        case 2:
        case 3: return number();
        case 4: return string();
        case 5:
        case 6: {
            json::Value items = json::array();
            for (std::uint64_t count = below(6); count > 0; --count) {
                items.append(value(depth - 1));
            }
            return items;
        }
        default: {
            json::Value members = json::object();
            // Now and then enough members for the index to be used.
            for (std::uint64_t count = below(10) == 0 ? 40 : below(6); count > 0; --count) {
                members.set(string(), value(depth - 1));
            }
            return members;
        }
    }
}

namespace {

std::filesystem::path new_directory() {
    static std::atomic<unsigned> number = 0;
    std::random_device random;
    for (;;) {
        std::filesystem::path path = std::filesystem::temp_directory_path() /
                                     ("jsonconverter-test-" + std::to_string(random()) + "-" + std::to_string(++number));
        if (std::filesystem::create_directory(path)) {
            return path;
        }
    }
}

}  // namespace

Directory::Directory() : path_(new_directory()) {}

Directory::~Directory() {
    std::error_code ignored;
    std::filesystem::permissions(path_, std::filesystem::perms::owner_all, ignored);
    std::filesystem::remove_all(path_, ignored);
}

std::string many_objects(std::size_t count) {
    std::string text = "[";
    for (std::size_t index = 0; index < count; ++index) {
        const std::string number = std::to_string(index);
        text += std::string(index == 0 ? "" : ",") + R"({"id":)" + number + R"(,"name":"item )" + number + "\"}";
    }
    return text + "]";
}

}  // namespace test
