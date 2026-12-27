#ifndef JSONCONVERTER_TESTS_SUPPORT_HPP
#define JSONCONVERTER_TESTS_SUPPORT_HPP

#include <jsonconverter/json.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <string_view>

namespace json = jsonconverter;

namespace jsonconverter {

inline std::ostream& operator<<(std::ostream& stream, ErrorCode code) { return stream << to_string(code); }
inline std::ostream& operator<<(std::ostream& stream, Kind kind) { return stream << to_string(kind); }

}  // namespace jsonconverter

namespace test {

/// Text with NUL bytes in it: bytes("a\0b").
template <std::size_t size>
std::string bytes(const char (&literal)[size]) {
    return std::string(literal, size - 1);
}

/// The error thrown by the action, or nothing if there was none.
template <class Action>
std::optional<json::Error> error_of(Action action) {
    try {
        action();
    } catch (const json::Error& error) {
        return error;
    }
    return std::nullopt;
}

template <class Action>
void expect_code(json::ErrorCode code, Action action) {
    const std::optional<json::Error> error = error_of(action);
    ASSERT_TRUE(error.has_value()) << "no error instead of " << code;
    EXPECT_EQ(error->code(), code) << error->what();
}

inline void expect_refused(std::string_view text, json::ErrorCode code, std::size_t line, std::size_t column,
                           const json::ReadOptions& options = {}) {
    SCOPED_TRACE("text: " + json::printable(text, 200));
    const json::ReadResult result = json::try_read(text, options);
    ASSERT_FALSE(result.ok()) << "read as " << json::write(result.value());
    EXPECT_EQ(result.error().code(), code) << result.error().what();
    ASSERT_TRUE(result.error().position().has_value());
    EXPECT_EQ(result.error().position()->line, line);
    EXPECT_EQ(result.error().position()->column, column);
    EXPECT_LE(result.error().position()->offset, text.size());
}

inline std::uint64_t bits(double number) {
    std::uint64_t result = 0;
    std::memcpy(&result, &number, sizeof result);
    return result;
}

/// Equal data, equal kinds of numbers, equal signs of zero, and members in the same order.
bool identical(const json::Value& left, const json::Value& right);

/// Random values with difficult strings and numbers. The same seed gives the same values.
class Generator {
public:
    explicit Generator(std::uint64_t seed) : random_(seed) {}

    std::uint64_t below(std::uint64_t limit) { return random_() % limit; }
    json::Value value(int depth);
    json::Value number();
    std::string string();
    double finite_double();

private:
    std::mt19937_64 random_;  // its output is fixed by the C++ standard, unlike the distributions
};

/// A directory for one test, empty at the start and removed at the end.
class Directory {
public:
    Directory();
    ~Directory();
    Directory(const Directory&) = delete;
    Directory& operator=(const Directory&) = delete;

    const std::filesystem::path& path() const { return path_; }
    std::filesystem::path operator/(std::string_view name) const { return path_ / name; }
    std::size_t entries() const {
        return static_cast<std::size_t>(std::distance(std::filesystem::directory_iterator(path_), {}));
    }

private:
    std::filesystem::path path_;
};

inline void put_file(const std::filesystem::path& file, std::string_view content) {
    std::ofstream(file, std::ios::binary) << content;
}

inline std::string content_of(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

/// The same small object many times: [{"id":0,"name":"item 0"},...]
std::string many_objects(std::size_t count);

}  // namespace test

#endif
