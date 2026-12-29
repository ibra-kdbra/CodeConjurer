// The six functions, the two units of angles, and exact values where there are any.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace trig {

inline constexpr double pi = 3.14159265358979323846;

enum class Function { Sin, Cos, Tan, Asin, Acos, Atan };
inline constexpr std::array<Function, 6> allFunctions = {Function::Sin,  Function::Cos,  Function::Tan,
                                                         Function::Asin, Function::Acos, Function::Atan};

constexpr int index(Function f) { return static_cast<int>(f); }
/// The inverse functions take a number and give an angle; the others take an angle and give a number.
constexpr bool isInverse(Function f) { return index(f) >= 3; }

const char* shortName(Function f);  // "asin"
const char* longName(Function f);   // "arc sine"
char keyOf(Function f);             // 'i'
std::optional<Function> functionNamed(std::string_view shortName);

class FunctionSet {
public:
    FunctionSet() = default;
    explicit FunctionSet(const std::vector<Function>& functions) {
        for (Function f : functions) set(f, true);
    }

    bool has(Function f) const { return (bits_ >> index(f)) & 1U; }
    void set(Function f, bool on) { bits_ = on ? bits_ | (1U << index(f)) : bits_ & ~(1U << index(f)); }
    void flip(Function f) { bits_ ^= 1U << index(f); }
    void clear() { bits_ = 0; }
    bool empty() const { return bits_ == 0; }
    bool anyInverse() const { return (bits_ & 0x38U) != 0; }
    bool anyDirect() const { return (bits_ & 0x07U) != 0; }
    bool operator==(FunctionSet other) const { return bits_ == other.bits_; }

private:
    unsigned bits_ = 0;
};

enum class Unit { Radians, Degrees };

/// A number, or a multiple of pi. The multiples are kept apart so that sin(pi) can be exactly 0.
struct Amount {
    double value = 0;
    bool ofPi = false;

    double plain() const { return ofPi ? value * pi : value; }
};

/// f(x), or nothing where the function is not defined. The unit is that of the angle, so x is in degrees for sin, cos and tan, and the
/// result is in degrees for asin, acos and atan. Multiples of 15 degrees give the exact value as far as a double can hold it.
std::optional<double> evaluate(Function f, Amount x, Unit unit);

/// Reads "1.5", "-2pi", "pi/2" or "3pi/4". Without allowPi only decimal numbers are taken.
std::optional<Amount> parseAmount(std::string_view text, bool allowPi);

}  // namespace trig
