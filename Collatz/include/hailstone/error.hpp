#pragma once

#include <stdexcept>
#include <string>

namespace hailstone {

// What went wrong, for callers that want to react instead of only showing the text.
enum class ErrorKind {
    not_a_number,   // the text is not a number in one of the accepted forms
    not_positive,   // a number, but zero or negative
    too_long,       // more decimal digits than the limit allows
    out_of_range,   // a count, range or setting outside of its documented range
    arithmetic      // subtraction below zero, division by zero, conversion of a negative integer
};

class Error : public std::runtime_error {
public:
    Error(ErrorKind kind, const std::string& text) : std::runtime_error(text), kind_(kind) {}
    ErrorKind kind() const noexcept { return kind_; }

private:
    ErrorKind kind_;
};

}  // namespace hailstone
