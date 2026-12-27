#pragma once

#include "runtime/runtime.h"

#include <cmath>
#include <string>

// The abstract operations of the ECMAScript standard that both engines and the
// library share. Those that can run script code, by calling toString or valueOf
// of an object, expect that their arguments are known to the garbage collection.
// A result that is a new cell has to be stored before other script code runs, or
// a KeepScope has to exist.

namespace jsteps {

// ------------------------------------------------------------- conversions

enum class Hint : std::uint8_t { None, Number, String };

Value toPrimitive(Runtime& runtime, Value value, Hint hint);
double toNumber(Runtime& runtime, Value value);
// Without the fraction; NaN gives 0. Infinities stay.
double toWhole(Runtime& runtime, Value value);
// For arguments that are positions: negative ones count from the end, and the
// result is between 0 and length. `missing` is used for undefined.
double toPlace(Runtime& runtime, Value value, double length, double missing);
String* toText(Runtime& runtime, Value value);
std::u16string_view toUnits(Runtime& runtime, Value value);
Key toKey(Runtime& runtime, Value value);
// The key as a value: a number or a string.
Value keyValue(Key key);
String* keyText(Runtime& runtime, Key key);
Value toObject(Runtime& runtime, Value value);

inline bool toBoolean(Value value) {
    if (value.isBoolean()) {
        return value.isTrue();
    }
    if (value.isNumber()) {
        const double number = value.number();
        return number != 0 && !std::isnan(number);
    }
    return value.isString() ? value.string()->length != 0 : value.isObject();
}

bool isCallable(Value value);
String* typeName(Runtime& runtime, Value value);

// --------------------------------------------------------------- operators

// + for operands that are not both numbers.
Value addValues(Runtime& runtime, Value left, Value right);
String* concatenate(Runtime& runtime, String* left, String* right);

enum class Arithmetic : std::uint8_t {
    Subtract,
    Multiply,
    Divide,
    Remainder,
    Power,
    ShiftLeft,
    ShiftRight,
    ShiftRightUnsigned,
    And,
    Or,
    Xor
};
double calculate(Arithmetic op, double left, double right);
Value calculate(Runtime& runtime, Arithmetic op, Value left, Value right);

enum class Order : std::uint8_t { Less, LessEqual, Greater, GreaterEqual };
inline bool compare(Order op, double left, double right) {
    switch (op) {
        case Order::Less: return left < right;
        case Order::LessEqual: return left <= right;
        case Order::Greater: return left > right;
        case Order::GreaterEqual: return left >= right;
    }
    return false;
}
bool compare(Runtime& runtime, Order op, Value left, Value right);

bool looselyEqual(Runtime& runtime, Value left, Value right);
bool strictlyEqual(Runtime& runtime, Value left, Value right);
bool sameValueZero(Runtime& runtime, Value left, Value right);  // NaN equals itself
bool sameValue(Runtime& runtime, Value left, Value right);      // and 0 differs from -0
bool hasProperty(Runtime& runtime, Value key, Value object);    // key in object
bool isInstance(Runtime& runtime, Value value, Value constructor);

// -------------------------------------------------------------- properties

// base[key], also for strings and other values that are no objects.
Value getProperty(Runtime& runtime, Value base, Key key);
void putProperty(Runtime& runtime, Value base, Key key, Value value);
void deleteProperty(Runtime& runtime, Value base, Key key);

// The same for a fixed name. `hint` remembers the place where the name was found.
inline Value getNamed(Runtime& runtime, Value base, String* name, std::uint16_t& hint) {
    if (base.isObject()) {
        const PropertyTable& table = base.object()->named;
        if (hint < table.used() && table.at(hint).has(name)) {
            return table.at(hint).value;
        }
        if (const NamedValue* found = table.find(name)) {
            hint = static_cast<std::uint16_t>(found - &table.at(0));
            return found->value;
        }
    }
    return getProperty(runtime, base, {name});
}
inline void putNamed(Runtime& runtime, Value base, String* name, Value value, std::uint16_t& hint) {
    if (base.isObject() && !base.object()->frozen) {
        const PropertyTable& table = base.object()->named;
        if (hint < table.used() && table.at(hint).has(name) && (table.at(hint).limits() & kReadOnly) == 0) {
            table.at(hint).value = value;
            return;
        }
        if (NamedValue* found = table.find(name); found != nullptr && (found->limits() & kReadOnly) == 0) {
            hint = static_cast<std::uint16_t>(found - &table.at(0));
            found->value = value;
            return;
        }
    }
    putProperty(runtime, base, {name}, value);
}

// base[key] with a key that is still to be converted. If the base is undefined or
// null the key is not converted, because the error comes first.
Value getComputedSlowly(Runtime& runtime, Value base, Value key);
void putComputedSlowly(Runtime& runtime, Value base, Value key, Value value);
Key toKeyOf(Runtime& runtime, Value base, Value key);
void deleteComputed(Runtime& runtime, Value base, Value key);

// The place of an element that exists, or null.
inline Value* findElement(Value base, Value key) {
    if (base.isObject() && key.isNumber()) {
        const double number = key.number();
        const Elements& elements = base.object()->elements;
        if (number >= 0 && number < elements.denseCount()) {
            const auto index = static_cast<std::uint32_t>(number);
            Value* place = elements.dense() + index;
            return index == number && !place->isHole() ? place : nullptr;
        }
    }
    return nullptr;
}
inline Value getComputed(Runtime& runtime, Value base, Value key) {
    const Value* place = findElement(base, key);
    return place != nullptr ? *place : getComputedSlowly(runtime, base, key);
}
inline void putComputed(Runtime& runtime, Value base, Value key, Value value) {
    Value* place = findElement(base, key);
    if (place != nullptr && !base.object()->frozen) {
        *place = value;
    } else {
        putComputedSlowly(runtime, base, key, value);
    }
}

// Only the object itself.
bool findOwn(Runtime& runtime, Object* object, Key key, Value& value);
bool isEnumerable(Object* object, Key key);
// Adds or replaces a property of an object without looking at prototypes, as an
// object literal does.
void defineProperty(Runtime& runtime, Object* object, Key key, Value value, unsigned limits = kOrdinary);
// Keys in the prescribed order as numbers and strings, without hidden ones.
void listKeys(Runtime& runtime, Object* object, std::vector<Value>& keys);

// All enumerable properties of `source` for { ...source } and Object.assign.
// `except` may be an array of keys that are left out.
void copyProperties(Runtime& runtime, Object* target, Value source, const ArrayObject* except);

// ------------------------------------------------------------------ arrays

void setLength(Runtime& runtime, ArrayObject* array, double length);
// The property `length` of any object as a number from 0 to 2^53 - 1.
double lengthOf(Runtime& runtime, Object* object);
ArrayObject* makeArray(Runtime& runtime, const Value* values, std::uint32_t count);
// The object `arguments` of a call.
Object* makeArguments(Runtime& runtime, const Value* values, std::uint32_t count);

// --------------------------------------------------------------- iteration

// For for-of, spreading and patterns. Null if the value cannot be iterated.
Iterator* iterate(Runtime& runtime, Value value);
// For for-in. null and undefined have no keys.
Iterator* iterateKeys(Runtime& runtime, Value value);
// The next value, or false at the end.
bool advance(Runtime& runtime, Iterator* iterator, Value& value);
// Adds all remaining values to an array.
void appendRest(Runtime& runtime, ArrayObject* array, Iterator* iterator);

// ---------------------------------------------------------------- messages

// How a value is named in an error message: 5, "text", #<Object>.
std::u16string describeValue(Runtime& runtime, Value value);
[[noreturn]] void raiseUndeclared(Runtime& runtime, const String* name);
[[noreturn]] void raiseUnset(Runtime& runtime, const String* name);
[[noreturn]] void raiseConstant(Runtime& runtime);
// Assigning to undefined, NaN or Infinity.
[[noreturn]] void raiseFixedGlobal(Runtime& runtime, const String* name);
enum class Misuse : std::uint8_t { NoFunction, NoConstructor, NotIterable, NoPattern };
// `what` is the text of the expression, for example `list.map`.
[[noreturn]] void raiseMisuse(Runtime& runtime, Misuse misuse, std::u16string_view what, Value value);

}  // namespace jsteps
