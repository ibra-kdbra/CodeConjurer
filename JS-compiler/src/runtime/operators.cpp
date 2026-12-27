#include "base/numbers.h"
#include "runtime/operations.h"

namespace jsteps {

String* concatenate(Runtime& runtime, String* left, String* right) {
    if (std::uint64_t{left->length} + right->length > kMaxStringLength) {
        runtime.raise(ErrorType::Range, "Invalid string length");
    }
    return joinStrings(runtime.heap, left, right);
}

Value addValues(Runtime& runtime, Value left, Value right) {
    if (left.isString() && right.isString()) {
        return Value::of(concatenate(runtime, left.string(), right.string()));
    }
    if (left.isNumber() && right.isNumber()) {
        return Value::number(left.number() + right.number());
    }
    const KeepScope scope(runtime.heap);
    left = toPrimitive(runtime, left, Hint::None);
    right = toPrimitive(runtime, right, Hint::None);
    if (left.isString() || right.isString()) {
        String* first = toText(runtime, left);
        String* second = toText(runtime, right);
        return Value::of(concatenate(runtime, first, second));
    }
    const double sum = toNumber(runtime, left);
    return Value::number(sum + toNumber(runtime, right));
}

double calculate(Arithmetic op, double left, double right) {
    switch (op) {
        case Arithmetic::Subtract: return left - right;
        case Arithmetic::Multiply: return left * right;
        case Arithmetic::Divide:
            // Division by zero is defined for the numbers of the script but not
            // for those of C++.
            if (right == 0) {
                if (left == 0 || std::isnan(left)) {
                    return std::nan("");
                }
                return std::signbit(left) == std::signbit(right) ? HUGE_VAL : -HUGE_VAL;
            }
            return left / right;
        case Arithmetic::Remainder: return remainderOf(left, right);
        case Arithmetic::Power: return powerOf(left, right);
        case Arithmetic::ShiftLeft: return static_cast<std::int32_t>(toUint32(left) << (toUint32(right) & 31));
        case Arithmetic::ShiftRight: return toInt32(left) >> (toUint32(right) & 31);
        case Arithmetic::ShiftRightUnsigned: return toUint32(left) >> (toUint32(right) & 31);
        case Arithmetic::And: return toInt32(left) & toInt32(right);
        case Arithmetic::Or: return toInt32(left) | toInt32(right);
        case Arithmetic::Xor: return toInt32(left) ^ toInt32(right);
    }
    return 0;
}

Value calculate(Runtime& runtime, Arithmetic op, Value left, Value right) {
    // The left operand is converted completely before the right one is looked at.
    const double first = toNumber(runtime, left);
    return Value::number(calculate(op, first, toNumber(runtime, right)));
}

bool compare(Runtime& runtime, Order op, Value left, Value right) {
    const KeepScope scope(runtime.heap);
    left = toPrimitive(runtime, left, Hint::Number);
    right = toPrimitive(runtime, right, Hint::Number);
    if (left.isString() && right.isString()) {
        const int order = left.string()->view(runtime.heap).compare(right.string()->view(runtime.heap));
        return compare(op, order, 0);
    }
    const double first = toNumber(runtime, left);
    return compare(op, first, toNumber(runtime, right));
}

bool strictlyEqual(Runtime& runtime, Value left, Value right) {
    if (left.isNumber() || right.isNumber()) {
        return left.isNumber() && right.isNumber() && left.number() == right.number();
    }
    if (left.isString() && right.isString()) {
        String* first = left.string();
        String* second = right.string();
        if (first == second) {
            return true;
        }
        if (first->length != second->length || (first->atom && second->atom)) {
            return false;
        }
        return first->view(runtime.heap) == second->view(runtime.heap);
    }
    return left.same(right);
}

bool sameValueZero(Runtime& runtime, Value left, Value right) {
    if (left.isNumber() && right.isNumber() && std::isnan(left.number()) && std::isnan(right.number())) {
        return true;
    }
    return strictlyEqual(runtime, left, right);
}

bool sameValue(Runtime& runtime, Value left, Value right) {
    return sameValueZero(runtime, left, right) &&
           !(left.isNumber() && left.number() == 0 && std::signbit(left.number()) != std::signbit(right.number()));
}

bool looselyEqual(Runtime& runtime, Value left, Value right) {
    if (left.isNullish() || right.isNullish()) {
        return left.isNullish() && right.isNullish();
    }
    if (left.isObject() != right.isObject()) {
        // A primitive value and an object: the object is converted.
        const KeepScope scope(runtime.heap);
        const bool leftIsObject = left.isObject();
        const Value primitive = toPrimitive(runtime, leftIsObject ? left : right, Hint::None);
        return leftIsObject ? looselyEqual(runtime, primitive, right) : looselyEqual(runtime, left, primitive);
    }
    if (left.isObject() || (left.isString() && right.isString())) {
        return strictlyEqual(runtime, left, right);
    }
    return toNumber(runtime, left) == toNumber(runtime, right);
}

bool hasProperty(Runtime& runtime, Value key, Value object) {
    if (!object.isObject()) {
        const KeepScope scope(runtime.heap);
        std::u16string text = u"Cannot use 'in' operator to search for '";
        text += toUnits(runtime, key);
        text += u"' in ";
        text += toUnits(runtime, object);
        runtime.raise(ErrorType::Type, text);
    }
    const Key wanted = toKey(runtime, key);
    Value ignored;
    for (Object* at = object.object(); at != nullptr; at = at->prototype) {
        if (findOwn(runtime, at, wanted, ignored)) {
            return true;
        }
    }
    return false;
}

bool isInstance(Runtime& runtime, Value value, Value constructor) {
    if (!constructor.isObject()) {
        runtime.raise(ErrorType::Type, "Right-hand side of 'instanceof' is not an object");
    }
    if (!isCallable(constructor)) {
        runtime.raise(ErrorType::Type, "Right-hand side of 'instanceof' is not callable");
    }
    while (constructor.object()->kind == CellKind::Bound) {
        constructor = static_cast<BoundFunction*>(constructor.object())->target;
    }
    if (!value.isObject()) {
        return false;
    }
    const Value prototype = getProperty(runtime, constructor, {runtime.names.prototype});
    if (!prototype.isObject()) {
        runtime.raise(ErrorType::Type, u"Function has non-object prototype '" + describeValue(runtime, prototype) +
                                           u"' in instanceof check");
    }
    for (const Object* at = value.object()->prototype; at != nullptr; at = at->prototype) {
        if (at == prototype.object()) {
            return true;
        }
    }
    return false;
}

}  // namespace jsteps
