#pragma once

#include <string>
#include <string_view>

namespace nodewise {

// A number the way people write it: "4.7k", "-3.3", "100nF", "1e-6", "10kohm". The complete rules are in the README.
struct ReadNumber {
    double value = 0;
    bool capital_mega = false;  // a capital M was read as milli
    bool bare_farad = false;    // a single capital F was read as femto
};

// Throws Error (syntax or invalid_value) with a text that names the word and the reason. Does not depend on the locale.
ReadNumber read_number(std::string_view text);

// The shortest text that read_number() turns into exactly the same value again.
std::string write_number(double value);

// `digits` significant digits in plain or scientific notation, always with '.' as decimal mark: "0.00012", "1.2e-07".
std::string format_plain(double value, int digits);

// `digits` significant digits with an engineering prefix: "833.333 mA", "4.7 kohm", "0 V".
std::string format_engineering(double value, std::string_view unit, int digits);

}  // namespace nodewise
