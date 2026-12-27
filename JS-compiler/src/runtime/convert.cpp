#include "base/numbers.h"
#include "base/unicode.h"
#include "runtime/operations.h"

#include <algorithm>
#include <limits>

namespace jsteps {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

}  // namespace

bool isCallable(Value value) { return value.isObject() && value.object()->isFunction(); }

String* typeName(Runtime& runtime, Value value) {
    const Runtime::Names& names = runtime.names;
    if (value.isNumber()) {
        return names.typeNumber;
    }
    if (value.isString()) {
        return names.typeString;
    }
    if (value.isBoolean()) {
        return names.typeBoolean;
    }
    if (value.isObject()) {
        return value.object()->isFunction() ? names.typeFunction : names.typeObject;
    }
    return value.isNull() ? names.typeObject : names.undefined;
}

Value toPrimitive(Runtime& runtime, Value value, Hint hint) {
    if (!value.isObject()) {
        return value;
    }
    String* order[2] = {runtime.names.valueOf, runtime.names.toString};
    if (hint == Hint::String) {
        std::swap(order[0], order[1]);
    }
    for (String* name : order) {
        const Value method = getProperty(runtime, value, {name});
        if (isCallable(method)) {
            const Value result = runtime.call(method, value);
            if (!result.isObject()) {
                return result;
            }
        }
    }
    runtime.raise(ErrorType::Type, "Cannot convert object to primitive value");
}

double toNumber(Runtime& runtime, Value value) {
    if (value.isNumber()) {
        return value.number();
    }
    if (value.isString()) {
        return textToNumber(value.string()->view(runtime.heap));
    }
    if (value.isObject()) {
        return toNumber(runtime, toPrimitive(runtime, value, Hint::Number));
    }
    if (value.isBoolean()) {
        return value.isTrue() ? 1 : 0;
    }
    return value.isNull() ? 0 : kNaN;
}

double toWhole(Runtime& runtime, Value value) {
    const double number = toNumber(runtime, value);
    return std::isnan(number) ? 0 : std::trunc(number) + 0.0;
}

double toPlace(Runtime& runtime, Value value, double length, double missing) {
    if (value.isUndefined()) {
        return missing;
    }
    const double place = toWhole(runtime, value);
    return place < 0 ? std::max(place + length, 0.0) : std::min(place, length);
}

String* toText(Runtime& runtime, Value value) {
    if (value.isString()) {
        return value.string();
    }
    if (value.isNumber()) {
        return runtime.numberText(value.number());
    }
    if (value.isObject()) {
        return toText(runtime, toPrimitive(runtime, value, Hint::String));
    }
    if (value.isBoolean()) {
        return value.isTrue() ? runtime.names.trueText : runtime.names.falseText;
    }
    return value.isNull() ? runtime.names.null : runtime.names.undefined;
}

std::u16string_view toUnits(Runtime& runtime, Value value) { return toText(runtime, value)->view(runtime.heap); }

Key toKey(Runtime& runtime, Value value) {
    if (value.isNumber()) {
        const double number = value.number();
        if (number >= 0 && number < Elements::kNone) {
            const auto index = static_cast<std::uint32_t>(number);
            if (index == number) {
                return {nullptr, index};
            }
        }
        return {runtime.heap.atom(runtime.numberText(number))};
    }
    if (value.isObject()) {
        return toKey(runtime, toPrimitive(runtime, value, Hint::String));
    }
    String* text = toText(runtime, value);
    std::uint32_t index = 0;
    if (text->length <= 10 && readArrayIndex(text->view(runtime.heap), index)) {
        return {nullptr, index};
    }
    return {runtime.heap.atom(text)};
}

Value keyValue(Key key) { return key.isIndex() ? Value::number(key.index) : Value::of(key.name); }

String* keyText(Runtime& runtime, Key key) { return key.isIndex() ? runtime.numberText(key.index) : key.name; }

Value toObject(Runtime& runtime, Value value) {
    if (value.isObject()) {
        return value;
    }
    Object* prototype = value.isNumber()    ? runtime.numberPrototype
                        : value.isString()  ? runtime.stringPrototype
                        : value.isBoolean() ? runtime.booleanPrototype
                                            : nullptr;
    if (prototype == nullptr) {
        runtime.raise(ErrorType::Type, "Cannot convert undefined or null to object");
    }
    return Value::of(runtime.heap.make<Wrapper>(0, prototype, value));
}

}  // namespace jsteps
