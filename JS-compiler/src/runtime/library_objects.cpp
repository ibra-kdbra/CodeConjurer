#include "runtime/display.h"
#include "runtime/library.h"
#include "runtime/operations.h"

#include <algorithm>
#include <cmath>

// Object, Function, Boolean and the error types.

namespace jsteps {

namespace {

Key keyOf(Value listed) {
    return listed.isNumber() ? Key{nullptr, static_cast<std::uint32_t>(listed.number())} : Key{listed.string()};
}

// ------------------------------------------------------------------ Object

Value objectConstructor(Runtime& runtime, NativeCall& call) {
    return call[0].isNullish() ? Value::of(runtime.makeObject()) : toObject(runtime, call[0]);
}

template <class Item>
Value listProperties(Runtime& runtime, NativeCall& call, Item item) {
    Object* object = toObject(runtime, call[0]).object();
    std::vector<Value> keys;
    listKeys(runtime, object, keys);
    ArrayObject* result = runtime.makeArray();
    for (const Value key : keys) {
        Value value;
        findOwn(runtime, object, keyOf(key), value);
        result->append(runtime.heap, item(Value::of(keyText(runtime, keyOf(key))), value));
    }
    return Value::of(result);
}

Value objectKeys(Runtime& runtime, NativeCall& call) {
    return listProperties(runtime, call, [](Value key, Value) { return key; });
}

Value objectValues(Runtime& runtime, NativeCall& call) {
    return listProperties(runtime, call, [](Value, Value value) { return value; });
}

Value objectEntries(Runtime& runtime, NativeCall& call) {
    return listProperties(runtime, call, [&](Value key, Value value) {
        const Value pair[2] = {key, value};
        return Value::of(makeArray(runtime, pair, 2));
    });
}

Value objectAssign(Runtime& runtime, NativeCall& call) {
    const Value target = toObject(runtime, call[0]);
    for (std::uint32_t i = 1; i < call.count; ++i) {
        if (call[i].isNullish()) {
            continue;
        }
        Object* source = toObject(runtime, call[i]).object();
        std::vector<Value> keys;
        listKeys(runtime, source, keys);
        for (const Value key : keys) {
            runtime.keep(key);
        }
        for (const Value key : keys) {
            Value value;
            // Writing to the length of an array can run script code, which may
            // delete other properties.
            if (findOwn(runtime, source, keyOf(key), value) && isEnumerable(source, keyOf(key))) {
                putProperty(runtime, target, keyOf(key), value);
            }
        }
    }
    return target;
}

Value objectFromEntries(Runtime& runtime, NativeCall& call) {
    Iterator* iterator = iterate(runtime, call[0]);
    if (iterator == nullptr) {
        raiseMisuse(runtime, Misuse::NotIterable, describeValue(runtime, call[0]), call[0]);
    }
    Object* result = runtime.makeObject();
    Value pair;
    while (advance(runtime, iterator, pair)) {
        if (!pair.isObject()) {
            runtime.raise(ErrorType::Type,
                          u"Iterator value " + describeValue(runtime, pair) + u" is not an entry object");
        }
        runtime.keep(pair);
        const Value key = getProperty(runtime, pair, {nullptr, 0});
        const Value value = runtime.keep(getProperty(runtime, pair, {nullptr, 1}));
        defineProperty(runtime, result, toKey(runtime, key), value);
    }
    return Value::of(result);
}

Value objectCreate(Runtime& runtime, NativeCall& call) {
    if (!call[0].isObject() && !call[0].isNull()) {
        runtime.raise(ErrorType::Type,
                      u"Object prototype may only be an Object or null: " + describeValue(runtime, call[0]));
    }
    if (!call[1].isUndefined()) {
        runtime.raise(ErrorType::Type, "Object.create with a list of properties is not supported");
    }
    return Value::of(
        runtime.heap.make<Object>(0, CellKind::Plain, call[0].isNull() ? nullptr : call[0].object()));
}

Value objectGetPrototypeOf(Runtime& runtime, NativeCall& call) {
    Object* prototype = toObject(runtime, call[0]).object()->prototype;
    return prototype == nullptr ? Value::null() : Value::of(prototype);
}

Value objectFreeze(Runtime& runtime, NativeCall& call) {
    if (call[0].isObject()) {
        if (isCallable(call[0])) {
            // Makes sure that the object in `prototype` exists.
            getProperty(runtime, call[0], {runtime.names.prototype});
        }
        call[0].object()->frozen = true;
    }
    return call[0];
}

Value objectIsFrozen(Runtime&, NativeCall& call) {
    return Value::boolean(!call[0].isObject() || call[0].object()->frozen);
}

Value objectIs(Runtime& runtime, NativeCall& call) { return Value::boolean(sameValue(runtime, call[0], call[1])); }

Value objectHasOwn(Runtime& runtime, NativeCall& call) {
    const Value object = toObject(runtime, call[0]);
    Value ignored;
    return Value::boolean(findOwn(runtime, object.object(), toKey(runtime, call[1]), ignored));
}

Value hasOwnProperty(Runtime& runtime, NativeCall& call) {
    const Key key = toKey(runtime, call[0]);
    Value ignored;
    return Value::boolean(findOwn(runtime, toObject(runtime, call.self).object(), key, ignored));
}

Value isPrototypeOf(Runtime& runtime, NativeCall& call) {
    if (!call[0].isObject()) {
        return Value::boolean(false);
    }
    const Object* self = toObject(runtime, call.self).object();
    const Object* at = call[0].object()->prototype;
    while (at != nullptr && at != self) {
        at = at->prototype;
    }
    return Value::boolean(at != nullptr);
}

Value objectToString(Runtime& runtime, NativeCall& call) {
    const Value self = call.self;
    std::string_view type = self.isUndefined() ? "Undefined"
                            : self.isNull()    ? "Null"
                            : self.isNumber()  ? "Number"
                            : self.isString()  ? "String"
                            : self.isBoolean() ? "Boolean"
                                               : "Object";
    if (self.isObject()) {
        switch (self.object()->kind) {
            case CellKind::Array: type = "Array"; break;
            case CellKind::Arguments: type = "Arguments"; break;
            case CellKind::Error: type = "Error"; break;
            case CellKind::Native:
            case CellKind::Closure:
            case CellKind::Bound: type = "Function"; break;
            case CellKind::Wrapper: {
                const Value value = static_cast<Wrapper*>(self.object())->primitive;
                type = value.isNumber() ? "Number" : value.isString() ? "String" : "Boolean";
                break;
            }
            default: break;
        }
    }
    return Value::of(makeString(runtime.heap, "[object " + std::string(type) + "]"));
}

Value objectValueOf(Runtime& runtime, NativeCall& call) { return toObject(runtime, call.self); }

// ---------------------------------------------------------------- Function

void needFunctionThis(Runtime& runtime, const NativeCall& call, std::string_view name) {
    if (!isCallable(call.self)) {
        runtime.raise(ErrorType::Type, "Function.prototype." + std::string(name) + " needs a function");
    }
}

Value functionCall(Runtime& runtime, NativeCall& call) {
    needFunctionThis(runtime, call, "call");
    const std::uint32_t given = std::min<std::uint32_t>(call.count, 1);
    return runtime.call(call.self, call[0], call.arguments + given, call.count - given);
}

Value functionApply(Runtime& runtime, NativeCall& call) {
    needFunctionThis(runtime, call, "apply");
    if (call[1].isNullish()) {
        return runtime.call(call.self, call[0]);
    }
    if (!call[1].isObject()) {
        runtime.raise(ErrorType::Type, "CreateListFromArrayLike called on non-object");
    }
    Object* list = call[1].object();
    const double length = lengthOf(runtime, list);
    if (length > 1e7) {
        runtime.raise(ErrorType::Range, "Too many arguments in function call");
    }
    const Places arguments(runtime.stack, static_cast<std::size_t>(length));
    for (std::uint32_t i = 0; i < length; ++i) {
        arguments[i] = getProperty(runtime, call[1], {nullptr, i});
    }
    return runtime.call(call.self, call[0], arguments.data(), static_cast<std::uint32_t>(length));
}

Value functionBind(Runtime& runtime, NativeCall& call) {
    needFunctionThis(runtime, call, "bind");
    auto* bound = runtime.heap.make<BoundFunction>(0, call.self.object()->prototype, call.self, call[0]);
    if (call.count > 1) {
        bound->arguments.assign(call.arguments + 1, call.arguments + call.count);
        runtime.heap.charge(bound->charged());
    }
    const Value name = getProperty(runtime, call.self, {runtime.names.name});
    const Value length = getProperty(runtime, call.self, {runtime.names.length});
    bound->name = concatenate(runtime, makeString(runtime.heap, u"bound "),
                              name.isString() ? name.string() : runtime.names.empty);
    if (length.isNumber()) {
        bound->length = std::max(0.0, std::trunc(length.number()) - static_cast<double>(bound->arguments.size()));
    }
    return Value::of(bound);
}

Value functionToString(Runtime& runtime, NativeCall& call) {
    needFunctionThis(runtime, call, "toString");
    return functionText(runtime, call.self.object());
}

// ----------------------------------------------------------------- Boolean

Value booleanConstructor(Runtime& runtime, NativeCall& call) {
    const Value value = Value::boolean(toBoolean(call[0]));
    return call.constructing ? toObject(runtime, value) : value;
}

Value booleanOf(Runtime& runtime, const NativeCall& call) {
    Value value = call.self;
    if (value.isObject() && value.object()->kind == CellKind::Wrapper) {
        value = static_cast<Wrapper*>(value.object())->primitive;
    }
    if (!value.isBoolean()) {
        runtime.raise(ErrorType::Type, "Boolean.prototype.valueOf requires that 'this' be a Boolean");
    }
    return value;
}

Value booleanToString(Runtime& runtime, NativeCall& call) {
    return Value::of(toText(runtime, booleanOf(runtime, call)));
}

Value booleanValueOf(Runtime& runtime, NativeCall& call) { return booleanOf(runtime, call); }

// ------------------------------------------------------------------- Error

template <ErrorType type>
Value errorConstructor(Runtime& runtime, NativeCall& call) {
    const Value message = call[0].isUndefined() ? Value() : Value::of(toText(runtime, call[0]));
    ErrorObject* error = runtime.makeError(type, message);
    if (call[1].isObject() && hasProperty(runtime, Value::of(runtime.names.cause), call[1])) {
        error->named.add(runtime.heap, runtime.names.cause, getProperty(runtime, call[1], {runtime.names.cause}),
                         kHidden);
    }
    return Value::of(error);
}

Value errorToString(Runtime& runtime, NativeCall& call) {
    if (!call.self.isObject()) {
        runtime.raise(ErrorType::Type, "Error.prototype.toString requires that 'this' be an object");
    }
    const auto part = [&](String* key, std::u16string_view missing) {
        const Value value = getProperty(runtime, call.self, {key});
        return value.isUndefined() ? makeString(runtime.heap, missing) : toText(runtime, runtime.keep(value));
    };
    String* name = part(runtime.names.name, u"Error");
    String* message = part(runtime.names.message, u"");
    if (name->length == 0 || message->length == 0) {
        return Value::of(name->length == 0 ? message : name);
    }
    String* start = concatenate(runtime, name, makeString(runtime.heap, u": "));
    return Value::of(concatenate(runtime, start, message));
}

}  // namespace

void installObjects(Runtime& runtime) {
    addFunctions(runtime, runtime.objectPrototype,
                 {{"hasOwnProperty", hasOwnProperty, 1},
                  {"isPrototypeOf", isPrototypeOf, 1},
                  {"toString", objectToString, 0},
                  {"valueOf", objectValueOf, 0}});
    Object* object = addConstructor(runtime, "Object", objectConstructor, 1, runtime.objectPrototype);
    addFunctions(runtime, object,
                 {{"keys", objectKeys, 1},
                  {"values", objectValues, 1},
                  {"entries", objectEntries, 1},
                  {"assign", objectAssign, 2},
                  {"fromEntries", objectFromEntries, 1},
                  {"create", objectCreate, 2},
                  {"getPrototypeOf", objectGetPrototypeOf, 1},
                  {"freeze", objectFreeze, 1},
                  {"isFrozen", objectIsFrozen, 1},
                  {"is", objectIs, 2},
                  {"hasOwn", objectHasOwn, 2}});
    addFunctions(runtime, runtime.functionPrototype,
                 {{"call", functionCall, 1},
                  {"apply", functionApply, 2},
                  {"bind", functionBind, 1},
                  {"toString", functionToString, 0}});
    runtime.booleanPrototype = runtime.makeObject();
    addFunctions(runtime, runtime.booleanPrototype,
                 {{"toString", booleanToString, 0}, {"valueOf", booleanValueOf, 0}});
    addConstructor(runtime, "Boolean", booleanConstructor, 1, runtime.booleanPrototype);
}

void installErrors(Runtime& runtime) {
    static constexpr struct {
        std::string_view name;
        NativeCode code;
    } kTypes[kErrorTypes] = {{"Error", errorConstructor<ErrorType::Error>},
                             {"TypeError", errorConstructor<ErrorType::Type>},
                             {"RangeError", errorConstructor<ErrorType::Range>},
                             {"ReferenceError", errorConstructor<ErrorType::Reference>},
                             {"SyntaxError", errorConstructor<ErrorType::Syntax>}};
    Object* general = nullptr;
    for (std::size_t i = 0; i < kErrorTypes; ++i) {
        Object* prototype = runtime.makeObject();
        runtime.errorPrototypes[i] = prototype;
        addValue(runtime, prototype, "name", Value::of(runtime.heap.atom(kTypes[i].name)));
        addValue(runtime, prototype, "message", Value::of(runtime.names.empty));
        Object* constructor = addConstructor(runtime, kTypes[i].name, kTypes[i].code, 1, prototype);
        if (i == 0) {
            general = constructor;
            addFunctions(runtime, prototype, {{"toString", errorToString, 0}});
        } else {
            prototype->prototype = runtime.errorPrototypes[0];
            constructor->prototype = general;
        }
    }
}

}  // namespace jsteps
