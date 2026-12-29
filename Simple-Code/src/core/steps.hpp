// Steps: how a method shows what it is doing.
//
// Every method takes a Steps object as its last argument. Usually it is empty and
// costs nothing. With a receiver, the method hands over one line of text for each
// intermediate state. The methods therefore know nothing about terminals.
#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "core/big.hpp"
#include "core/wide.hpp"

namespace algo {

class Steps {
public:
    Steps() = default;
    explicit Steps(std::function<void(const std::string&)> receiver) : receiver_(std::move(receiver)) {}

    explicit operator bool() const { return static_cast<bool>(receiver_); }
    void operator()(const std::string& line) const { receiver_(line); }

private:
    std::function<void(const std::string&)> receiver_;
};

inline std::string toText(const std::string& value) { return value; }
inline std::string toText(const Wide& value) { return value.toString(); }
inline std::string toText(const Big& value) { return value.toString(); }
inline std::string toText(int value) { return std::to_string(value); }
inline std::string toText(std::int64_t value) { return std::to_string(value); }
inline std::string toText(std::uint64_t value) { return std::to_string(value); }

template <typename List>
std::string joinText(const List& list, const char* separator = " ") {
    std::string text;
    bool first = true;
    for (const auto& value : list) {
        if (!first) text += separator;
        first = false;
        text += toText(value);
    }
    return text;
}

} // namespace algo
