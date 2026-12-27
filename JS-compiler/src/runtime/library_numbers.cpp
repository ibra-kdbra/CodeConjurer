#include "base/numbers.h"
#include "runtime/library.h"
#include "runtime/operations.h"

#include <cmath>
#include <limits>

// Number, Math and the global functions for numbers.

namespace jsteps {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr double kLargestSafe = 9007199254740991.0;

Value numberConstructor(Runtime& runtime, NativeCall& call) {
    const Value value = Value::number(call.count == 0 ? 0 : toNumber(runtime, call[0]));
    return call.constructing ? toObject(runtime, value) : value;
}

double numberOf(Runtime& runtime, const NativeCall& call, std::string_view function) {
    Value value = call.self;
    if (value.isObject() && value.object()->kind == CellKind::Wrapper) {
        value = static_cast<Wrapper*>(value.object())->primitive;
    }
    if (!value.isNumber()) {
        runtime.raise(ErrorType::Type,
                      "Number.prototype." + std::string(function) + " requires that 'this' be a Number");
    }
    return value.number();
}

Value numberValueOf(Runtime& runtime, NativeCall& call) {
    return Value::number(numberOf(runtime, call, "valueOf"));
}

Value numberToString(Runtime& runtime, NativeCall& call) {
    const double value = numberOf(runtime, call, "toString");
    const double radix = call[0].isUndefined() ? 10 : toWhole(runtime, call[0]);
    if (radix < 2 || radix > 36) {
        runtime.raise(ErrorType::Range, "toString() radix must be between 2 and 36");
    }
    return Value::of(makeString(runtime.heap, numberToRadix(value, static_cast<unsigned>(radix))));
}

Value numberToFixedText(Runtime& runtime, NativeCall& call) {
    const double value = numberOf(runtime, call, "toFixed");
    const double decimals = toWhole(runtime, call[0]);
    if (decimals < 0 || decimals > 100) {
        runtime.raise(ErrorType::Range, "toFixed() digits argument must be between 0 and 100");
    }
    return Value::of(makeString(runtime.heap, numberToFixed(value, static_cast<unsigned>(decimals))));
}

bool isWhole(Value value) {
    return value.isNumber() && std::isfinite(value.number()) && value.number() == std::trunc(value.number());
}

Value numberIsInteger(Runtime&, NativeCall& call) { return Value::boolean(isWhole(call[0])); }
Value numberIsSafeInteger(Runtime&, NativeCall& call) {
    return Value::boolean(isWhole(call[0]) && std::fabs(call[0].number()) <= kLargestSafe);
}
Value numberIsFinite(Runtime&, NativeCall& call) {
    return Value::boolean(call[0].isNumber() && std::isfinite(call[0].number()));
}
Value numberIsNaN(Runtime&, NativeCall& call) {
    return Value::boolean(call[0].isNumber() && std::isnan(call[0].number()));
}

Value globalIsFinite(Runtime& runtime, NativeCall& call) {
    return Value::boolean(std::isfinite(toNumber(runtime, call[0])));
}
Value globalIsNaN(Runtime& runtime, NativeCall& call) {
    return Value::boolean(std::isnan(toNumber(runtime, call[0])));
}

Value globalParseInt(Runtime& runtime, NativeCall& call) {
    const std::u16string_view text = toUnits(runtime, call[0]);
    return Value::number(leadingInteger(text, toInt32(toNumber(runtime, call[1]))));
}

Value globalParseFloat(Runtime& runtime, NativeCall& call) {
    return Value::number(leadingNumber(toUnits(runtime, call[0])));
}

// -------------------------------------------------------------------- Math

template <double (*function)(double)>
Value mathFunction(Runtime& runtime, NativeCall& call) {
    return Value::number(function(toNumber(runtime, call[0])));
}

// The function for double misses 3 as the cube root of 27 by one step.
double cubeRoot(double value) { return static_cast<double>(std::cbrt(static_cast<long double>(value))); }

double roundHalfUp(double value) {
    const double below = std::floor(value);
    const double result = value - below >= 0.5 ? below + 1 : below;
    return std::copysign(result, value);  // -0.2 gives -0
}

double signOf(double value) { return value > 0 ? 1 : value < 0 ? -1 : value; }

Value mathPow(Runtime& runtime, NativeCall& call) {
    const double base = toNumber(runtime, call[0]);
    return Value::number(powerOf(base, toNumber(runtime, call[1])));
}

Value mathAtan2(Runtime& runtime, NativeCall& call) {
    const double y = toNumber(runtime, call[0]);
    return Value::number(std::atan2(y, toNumber(runtime, call[1])));
}

// Largest value for `sign` 1, smallest for -1. All arguments are converted, and
// 0 counts as larger than -0.
template <int sign>
Value mathExtreme(Runtime& runtime, NativeCall& call) {
    double result = -kInfinity;
    for (std::uint32_t i = 0; i < call.count; ++i) {
        const double value = sign * toNumber(runtime, call.arguments[i]);
        if (std::isnan(value) || std::isnan(result)) {
            result = kNaN;
        } else if (value > result || (value == 0 && result == 0 && std::signbit(result))) {
            result = value;
        }
    }
    return Value::number(sign * result);
}

Value mathHypot(Runtime& runtime, NativeCall& call) {
    double largest = 0;
    bool isNaN = false;
    std::vector<double> values;
    for (std::uint32_t i = 0; i < call.count; ++i) {
        const double value = std::fabs(toNumber(runtime, call.arguments[i]));
        isNaN = isNaN || std::isnan(value);
        largest = value > largest ? value : largest;
        values.push_back(value);
    }
    if (largest == kInfinity || isNaN || largest == 0) {
        return Value::number(largest == kInfinity ? kInfinity : isNaN ? kNaN : 0);
    }
    // Scaled so that the squares cannot overflow, and summed up with a second
    // number that collects what gets lost by rounding.
    double sum = 0;
    double lost = 0;
    for (const double value : values) {
        const double part = value / largest;
        const double term = part * part - lost;
        const double next = sum + term;
        lost = (next - sum) - term;
        sum = next;
    }
    return Value::number(std::sqrt(sum) * largest);
}

Value mathRandom(Runtime& runtime, NativeCall&) { return Value::number(runtime.random()); }

}  // namespace

void installNumbers(Runtime& runtime) {
    constexpr unsigned kFixed = kHidden | kReadOnly | kPermanent;
    addValue(runtime, runtime.globals, "NaN", Value::number(kNaN), kFixed);
    addValue(runtime, runtime.globals, "Infinity", Value::number(kInfinity), kFixed);
    addFunctions(runtime, runtime.globals,
                 {{"parseInt", globalParseInt, 2},
                  {"parseFloat", globalParseFloat, 1},
                  {"isNaN", globalIsNaN, 1},
                  {"isFinite", globalIsFinite, 1}});

    runtime.numberPrototype = runtime.makeObject();
    addFunctions(runtime, runtime.numberPrototype,
                 {{"toString", numberToString, 1}, {"toFixed", numberToFixedText, 1}, {"valueOf", numberValueOf, 0}});
    Object* number = addConstructor(runtime, "Number", numberConstructor, 1, runtime.numberPrototype);
    addFunctions(runtime, number,
                 {{"isInteger", numberIsInteger, 1},
                  {"isSafeInteger", numberIsSafeInteger, 1},
                  {"isFinite", numberIsFinite, 1},
                  {"isNaN", numberIsNaN, 1}});
    // The same functions as the global ones, not copies.
    for (const std::string_view name : {"parseInt", "parseFloat"}) {
        addValue(runtime, number, name, runtime.globals->named.find(runtime.heap.atom(name))->value);
    }
    const auto constant = [&](Object* target, std::string_view name, double value) {
        addValue(runtime, target, name, Value::number(value), kFixed);
    };
    constant(number, "EPSILON", std::numeric_limits<double>::epsilon());
    constant(number, "MAX_SAFE_INTEGER", kLargestSafe);
    constant(number, "MIN_SAFE_INTEGER", -kLargestSafe);
    constant(number, "MAX_VALUE", std::numeric_limits<double>::max());
    constant(number, "MIN_VALUE", std::numeric_limits<double>::denorm_min());
    constant(number, "POSITIVE_INFINITY", kInfinity);
    constant(number, "NEGATIVE_INFINITY", -kInfinity);
    constant(number, "NaN", kNaN);

    Object* math = runtime.makeObject();
    addValue(runtime, runtime.globals, "Math", Value::of(math));
    constant(math, "PI", 3.141592653589793);
    constant(math, "E", 2.718281828459045);
    constant(math, "LN2", 0.6931471805599453);
    constant(math, "LN10", 2.302585092994046);
    constant(math, "LOG2E", 1.4426950408889634);
    constant(math, "LOG10E", 0.4342944819032518);
    constant(math, "SQRT2", 1.4142135623730951);
    constant(math, "SQRT1_2", 0.7071067811865476);
    addFunctions(runtime, math,
                 {{"abs", mathFunction<std::fabs>, 1},     {"floor", mathFunction<std::floor>, 1},
                  {"ceil", mathFunction<std::ceil>, 1},    {"round", mathFunction<roundHalfUp>, 1},
                  {"trunc", mathFunction<std::trunc>, 1},  {"sign", mathFunction<signOf>, 1},
                  {"sqrt", mathFunction<std::sqrt>, 1},    {"cbrt", mathFunction<cubeRoot>, 1},
                  {"exp", mathFunction<std::exp>, 1},      {"log", mathFunction<std::log>, 1},
                  {"log2", mathFunction<std::log2>, 1},    {"log10", mathFunction<std::log10>, 1},
                  {"sin", mathFunction<std::sin>, 1},      {"cos", mathFunction<std::cos>, 1},
                  {"tan", mathFunction<std::tan>, 1},      {"asin", mathFunction<std::asin>, 1},
                  {"acos", mathFunction<std::acos>, 1},    {"atan", mathFunction<std::atan>, 1},
                  {"atan2", mathAtan2, 2},                 {"pow", mathPow, 2},
                  {"max", mathExtreme<1>, 2},              {"min", mathExtreme<-1>, 2},
                  {"hypot", mathHypot, 2},                 {"random", mathRandom, 0}});
}

}  // namespace jsteps
