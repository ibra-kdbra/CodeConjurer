#include "base/numbers.h"
#include "base/unicode.h"
#include "runtime/display.h"
#include "runtime/operations.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace jsteps {

namespace {

// Text of a wrapped or plain string value, or null.
String* stringOf(Value value) { return value.isString() ? value.string() : nullptr; }

String* wrappedString(const Object* object) {
    return object->kind == CellKind::Wrapper ? stringOf(static_cast<const Wrapper*>(object)->primitive) : nullptr;
}

// Index and length of strings, which are no real properties.
bool findInString(Runtime& runtime, String* text, Key key, Value& value) {
    if (key.isIndex()) {
        if (key.index >= text->length) {
            return false;
        }
        value = Value::of(runtime.character(text->view(runtime.heap)[key.index]));
        return true;
    }
    if (key.name != runtime.names.length) {
        return false;
    }
    value = Value::number(text->length);
    return true;
}

// The object in `prototype` of a function is made when it is first needed.
void makePrototype(Runtime& runtime, Closure* closure) {
    closure->hasPrototype = true;
    const KeepScope scope(runtime.heap);
    Object* prototype = runtime.makeObject();
    prototype->named.add(runtime.heap, runtime.names.constructor, Value::of(closure), kHidden);
    closure->named.add(runtime.heap, runtime.names.prototype, Value::of(prototype), kHidden | kPermanent);
}

void nameAndLength(Runtime& runtime, const Object* object, String*& name, double& length) {
    name = nullptr;
    if (object->kind == CellKind::Native) {
        const auto* native = static_cast<const NativeFunction*>(object);
        name = native->name;
        length = native->length;
    } else if (object->kind == CellKind::Closure) {
        const auto* closure = static_cast<const Closure*>(object);
        name = closure->name != nullptr ? closure->name : closure->info->name;
        length = closure->info->length;
    } else {
        const auto* bound = static_cast<const BoundFunction*>(object);
        name = bound->name;
        length = bound->length;
    }
    if (name == nullptr) {
        name = runtime.names.empty;
    }
}

// name, length and prototype of functions.
bool findInFunction(Runtime& runtime, Object* object, String* key, Value& value) {
    auto* function = static_cast<FunctionObject*>(object);
    const Runtime::Names& names = runtime.names;
    if (key == names.prototype && object->kind == CellKind::Closure) {
        auto* closure = static_cast<Closure*>(object);
        if (closure->info->constructs && !closure->hasPrototype) {
            makePrototype(runtime, closure);
            value = object->named.find(key)->value;
            return true;
        }
        return false;
    }
    const bool isName = key == names.name && !function->nameDeleted;
    const bool isLength = key == names.length && !function->lengthDeleted;
    if (!isName && !isLength) {
        return false;
    }
    String* name = nullptr;
    double length = 0;
    nameAndLength(runtime, object, name, length);
    value = isName ? Value::of(name) : Value::number(length);
    return true;
}

// Properties that are no entries of the tables. They cannot be written, except
// for the length of an array.
bool findSpecial(Runtime& runtime, Object* object, Key key, Value& value) {
    switch (object->kind) {
        case CellKind::Array:
            if (key.name != runtime.names.length) {
                return false;
            }
            value = Value::number(static_cast<const ArrayObject*>(object)->length);
            return true;
        case CellKind::Native:
        case CellKind::Closure:
        case CellKind::Bound: return !key.isIndex() && findInFunction(runtime, object, key.name, value);
        case CellKind::Wrapper: {
            String* text = wrappedString(object);
            return text != nullptr && findInString(runtime, text, key, value);
        }
        default: return false;
    }
}

[[noreturn]] void raiseReadOnly(Runtime& runtime, Key key, Value base) {
    std::u16string text = u"Cannot assign to read only property '";
    text += keyText(runtime, key)->view(runtime.heap);
    text += u"' of ";
    if (base.isObject() && !isCallable(base)) {
        text += u"object '" + std::u16string(base.object()->isArray() ? u"[object Array]" : u"#<Object>") + u"'";
    } else {
        text += typeName(runtime, base)->view(runtime.heap);
        text += u" '";
        text += toUnits(runtime, base);
        text += u"'";
    }
    runtime.raise(ErrorType::Type, text);
}

[[noreturn]] void raiseNoObject(Runtime& runtime, Value base, Value key, bool writing) {
    std::u16string text = writing ? u"Cannot set properties of " : u"Cannot read properties of ";
    text += base.isNull() ? u"null" : u"undefined";
    text += writing ? u" (setting '" : u" (reading '";
    text += key.isObject() ? describeValue(runtime, key) : std::u16string(toUnits(runtime, key));
    text += u"')";
    runtime.raise(ErrorType::Type, text);
}

Object* prototypeOf(Runtime& runtime, Value base) {
    if (base.isString()) {
        return runtime.stringPrototype;
    }
    if (base.isNumber()) {
        return runtime.numberPrototype;
    }
    return base.isBoolean() ? runtime.booleanPrototype : nullptr;
}

void putOnPrimitive(Runtime& runtime, Value base, Key key) {
    if (base.isString()) {
        Value ignored;
        if (findInString(runtime, base.string(), key, ignored)) {
            raiseReadOnly(runtime, key, base);
        }
    }
    std::u16string text = u"Cannot create property '";
    text += keyText(runtime, key)->view(runtime.heap);
    text += u"' on ";
    text += typeName(runtime, base)->view(runtime.heap);
    text += u" '";
    text += toUnits(runtime, base);
    text += u"'";
    runtime.raise(ErrorType::Type, text);
}

enum class Access : std::uint8_t { Missing, Writable, ReadOnly };

Access accessTo(Runtime& runtime, Object* object, Key key) {
    if (key.isIndex()) {
        if (object->elements.has(key.index)) {
            return object->frozen ? Access::ReadOnly : Access::Writable;
        }
    } else if (const NamedValue* found = object->named.find(key.name)) {
        return object->frozen || (found->limits() & kReadOnly) != 0 ? Access::ReadOnly : Access::Writable;
    }
    Value ignored;
    if (!findSpecial(runtime, object, key, ignored)) {
        return Access::Missing;
    }
    const bool writable =
        object->isArray() || (object->kind == CellKind::Closure && key.name == runtime.names.prototype);
    return writable && !object->frozen ? Access::Writable : Access::ReadOnly;
}

}  // namespace

bool findOwn(Runtime& runtime, Object* object, Key key, Value& value) {
    if (key.isIndex()) {
        value = object->elements.get(key.index);
        return !value.isHole() || findSpecial(runtime, object, key, value);
    }
    if (const NamedValue* found = object->named.find(key.name)) {
        value = found->value;
        return true;
    }
    return findSpecial(runtime, object, key, value);
}

bool isEnumerable(Object* object, Key key) {
    if (key.isIndex()) {
        const String* text = wrappedString(object);
        return object->elements.has(key.index) || (text != nullptr && key.index < text->length);
    }
    const NamedValue* found = object->named.find(key.name);
    return found != nullptr && (found->limits() & kHidden) == 0;
}

Value getProperty(Runtime& runtime, Value base, Key key) {
    Object* at = nullptr;
    Value value;
    if (base.isObject()) {
        at = base.object();
    } else {
        if (base.isString() && findInString(runtime, base.string(), key, value)) {
            return value;
        }
        at = prototypeOf(runtime, base);
        if (at == nullptr) {
            raiseNoObject(runtime, base, keyValue(key), false);
        }
    }
    for (; at != nullptr; at = at->prototype) {
        if (findOwn(runtime, at, key, value)) {
            return value;
        }
    }
    return Value();
}

void putProperty(Runtime& runtime, Value base, Key key, Value value) {
    if (!base.isObject()) {
        if (prototypeOf(runtime, base) == nullptr) {
            raiseNoObject(runtime, base, keyValue(key), true);
        }
        putOnPrimitive(runtime, base, key);
    }
    Object* object = base.object();
    // A property of a prototype that cannot be written prevents a new one.
    Access access = accessTo(runtime, object, key);
    const bool isNew = access == Access::Missing;
    for (Object* above = object->prototype; above != nullptr && access == Access::Missing; above = above->prototype) {
        access = accessTo(runtime, above, key);
    }
    if (access == Access::ReadOnly) {
        raiseReadOnly(runtime, key, base);
    }
    if (isNew && object->frozen) {
        std::u16string text = u"Cannot add property ";
        text += keyText(runtime, key)->view(runtime.heap);
        text += u", object is not extensible";
        runtime.raise(ErrorType::Type, text);
    }
    if (object->isArray() && key.name == runtime.names.length) {
        double length = toNumber(runtime, value);
        if (value.isObject()) {
            // The standard converts it twice, and both results have to agree.
            const double second = toNumber(runtime, value);
            length = toUint32(length) == second ? second : -1;
        }
        setLength(runtime, static_cast<ArrayObject*>(object), length);
        return;
    }
    defineProperty(runtime, object, key, value);
}

void defineProperty(Runtime& runtime, Object* object, Key key, Value value, unsigned limits) {
    if (key.isIndex()) {
        object->elements.set(runtime.heap, key.index, value);
        if (object->isArray()) {
            auto* array = static_cast<ArrayObject*>(object);
            array->length = std::max(array->length, key.index + 1);
        }
        return;
    }
    if (NamedValue* found = object->named.find(key.name)) {
        found->value = value;
        return;
    }
    object->named.add(runtime.heap, key.name, value, limits);
}

void deleteProperty(Runtime& runtime, Value base, Key key) {
    if (base.isNullish()) {
        runtime.raise(ErrorType::Type, "Cannot convert undefined or null to object");
    }
    const auto refuse = [&] {
        std::u16string text = u"Cannot delete property '";
        text += keyText(runtime, key)->view(runtime.heap);
        text += u"' of ";
        text += base.isObject() && !base.object()->isFunction() && wrappedString(base.object()) == nullptr
                    ? std::u16string(base.object()->isArray() ? u"[object Array]" : u"#<Object>")
                    : std::u16string(toUnits(runtime, base));
        runtime.raise(ErrorType::Type, text);
    };
    Value ignored;
    if (!base.isObject()) {
        if (base.isString() && findInString(runtime, base.string(), key, ignored)) {
            refuse();
        }
        return;
    }
    Object* object = base.object();
    if (!findOwn(runtime, object, key, ignored)) {
        return;
    }
    if (object->frozen) {
        refuse();
    }
    if (key.isIndex() && object->elements.has(key.index)) {
        object->elements.remove(runtime.heap, key.index);
        return;
    }
    if (NamedValue* found = key.isIndex() ? nullptr : object->named.find(key.name)) {
        if ((found->limits() & kPermanent) != 0) {
            refuse();
        }
        object->named.remove(runtime.heap, found);
        return;
    }
    if (object->isFunction()) {
        auto* function = static_cast<FunctionObject*>(object);
        (key.name == runtime.names.name ? function->nameDeleted : function->lengthDeleted) = true;
        return;
    }
    refuse();
}

Key toKeyOf(Runtime& runtime, Value base, Value key) {
    if (base.isNullish()) {
        raiseNoObject(runtime, base, key, false);
    }
    return toKey(runtime, key);
}

Value getComputedSlowly(Runtime& runtime, Value base, Value key) {
    return getProperty(runtime, base, toKeyOf(runtime, base, key));
}

void putComputedSlowly(Runtime& runtime, Value base, Value key, Value value) {
    if (base.isNullish()) {
        raiseNoObject(runtime, base, key, true);
    }
    const KeepScope scope(runtime.heap);
    putProperty(runtime, base, toKey(runtime, key), value);
}

void deleteComputed(Runtime& runtime, Value base, Value key) {
    const KeepScope scope(runtime.heap);
    deleteProperty(runtime, base, base.isNullish() ? Key{} : toKey(runtime, key));
}

void listKeys(Runtime& runtime, Object* object, std::vector<Value>& keys) {
    if (const String* text = wrappedString(object)) {
        runtime.heap.check(text->length * sizeof(Value));
        for (std::uint32_t i = 0; i < text->length; ++i) {
            keys.push_back(Value::number(i));
        }
    }
    const Elements& elements = object->elements;
    for (std::uint32_t at = elements.next(0); at != Elements::kNone; at = elements.next(at + 1)) {
        keys.push_back(Value::number(at));
    }
    const PropertyTable& named = object->named;
    for (std::uint32_t i = 0; i < named.used(); ++i) {
        const NamedValue& property = named.at(i);
        if (property.key() != nullptr && (property.limits() & kHidden) == 0) {
            keys.push_back(Value::of(property.key()));
        }
    }
}

void copyProperties(Runtime& runtime, Object* target, Value source, const ArrayObject* except) {
    if (source.isNullish()) {
        return;
    }
    const KeepScope scope(runtime.heap);
    Object* from = toObject(runtime, source).object();
    std::unordered_set<std::uint64_t> left;
    if (except != nullptr) {
        for (std::uint32_t i = 0; i < except->length; ++i) {
            const Key key = toKey(runtime, except->elements.get(i));
            left.insert(keyValue(key).bits());
        }
    }
    std::vector<Value> keys;
    listKeys(runtime, from, keys);
    for (const Value key : keys) {
        const Key wanted = key.isNumber() ? Key{nullptr, static_cast<std::uint32_t>(key.number())} : Key{key.string()};
        Value value;
        if (left.count(keyValue(wanted).bits()) == 0 && findOwn(runtime, from, wanted, value)) {
            defineProperty(runtime, target, wanted, value);
        }
    }
}

// ------------------------------------------------------------------ arrays

void setLength(Runtime& runtime, ArrayObject* array, double length) {
    if (!(length >= 0 && length <= 4294967295.0 && length == std::floor(length))) {
        runtime.raise(ErrorType::Range, "Invalid array length");
    }
    if (array->frozen) {
        raiseReadOnly(runtime, {runtime.names.length}, Value::of(array));
    }
    const auto wanted = static_cast<std::uint32_t>(length);
    if (wanted < array->length) {
        array->elements.truncate(runtime.heap, wanted);
    }
    array->length = wanted;
}

double lengthOf(Runtime& runtime, Object* object) {
    if (object->isArray()) {
        return static_cast<ArrayObject*>(object)->length;
    }
    const double length = toWhole(runtime, getProperty(runtime, Value::of(object), {runtime.names.length}));
    return std::min(std::max(length, 0.0), 9007199254740991.0);
}

namespace {

void fill(Runtime& runtime, Object* object, const Value* values, std::uint32_t count) {
    object->elements.reserve(runtime.heap, count);
    for (std::uint32_t i = 0; i < count; ++i) {
        object->elements.set(runtime.heap, i, values[i]);
    }
}

}  // namespace

ArrayObject* makeArray(Runtime& runtime, const Value* values, std::uint32_t count) {
    ArrayObject* array = runtime.makeArray();
    fill(runtime, array, values, count);
    array->length = count;
    return array;
}

Object* makeArguments(Runtime& runtime, const Value* values, std::uint32_t count) {
    auto* object = runtime.heap.make<Object>(0, CellKind::Arguments, runtime.objectPrototype);
    fill(runtime, object, values, count);
    object->named.add(runtime.heap, runtime.names.length, Value::number(count), kHidden);
    return object;
}

// --------------------------------------------------------------- iteration

Iterator* iterate(Runtime& runtime, Value value) {
    if (value.isString()) {
        return runtime.heap.make<Iterator>(0, Iterator::Form::Characters, value);
    }
    if (value.isObject()) {
        if (String* text = wrappedString(value.object())) {
            return runtime.heap.make<Iterator>(0, Iterator::Form::Characters, Value::of(text));
        }
        if (value.object()->isArray() || value.object()->kind == CellKind::Arguments) {
            return runtime.heap.make<Iterator>(0, Iterator::Form::Elements, value);
        }
    }
    return nullptr;
}

Iterator* iterateKeys(Runtime& runtime, Value value) {
    const KeepScope scope(runtime.heap);
    auto* iterator = runtime.heap.make<Iterator>(0, Iterator::Form::Keys, Value());
    if (value.isNullish()) {
        return iterator;
    }
    iterator->source = toObject(runtime, value);
    std::vector<Value>& keys = iterator->keys;
    Object* object = iterator->source.object();
    listKeys(runtime, object, keys);
    // Keys of the prototypes follow. The first object that has a property counts,
    // even if it is hidden there.
    for (Object* above = object->prototype; above != nullptr; above = above->prototype) {
        std::vector<Value> more;
        listKeys(runtime, above, more);
        for (const Value key : more) {
            const Key wanted =
                key.isNumber() ? Key{nullptr, static_cast<std::uint32_t>(key.number())} : Key{key.string()};
            bool known = false;
            Value ignored;
            for (Object* below = object; below != above && !known; below = below->prototype) {
                known = findOwn(runtime, below, wanted, ignored);
            }
            if (!known) {
                keys.push_back(key);
            }
        }
    }
    keys.shrink_to_fit();
    runtime.heap.charge(iterator->charged());
    return iterator;
}

namespace {

bool nextElement(Runtime& runtime, Iterator* iterator, Value& value) {
    Object* object = iterator->source.object();
    if (iterator->done || iterator->position >= lengthOf(runtime, object)) {
        iterator->done = true;
        return false;
    }
    value = object->elements.get(iterator->position);
    if (value.isHole()) {
        value = getProperty(runtime, iterator->source, {nullptr, iterator->position});
    }
    if (++iterator->position == Elements::kNone) {
        iterator->done = true;
    }
    return true;
}

bool nextKey(Runtime& runtime, Iterator* iterator, Value& value) {
    while (iterator->position < iterator->keys.size()) {
        const Value key = iterator->keys[iterator->position++];
        const Key wanted = key.isNumber() ? Key{nullptr, static_cast<std::uint32_t>(key.number())} : Key{key.string()};
        // What was deleted in the meantime is left out.
        for (Object* at = iterator->source.object(); at != nullptr; at = at->prototype) {
            Value ignored;
            if (findOwn(runtime, at, wanted, ignored)) {
                value = Value::of(keyText(runtime, wanted));
                return true;
            }
        }
    }
    return false;
}

}  // namespace

bool advance(Runtime& runtime, Iterator* iterator, Value& value) {
    switch (iterator->form) {
        case Iterator::Form::Elements: return nextElement(runtime, iterator, value);
        case Iterator::Form::Keys: return nextKey(runtime, iterator, value);
        case Iterator::Form::Characters: break;
    }
    const std::u16string_view units = iterator->source.string()->view(runtime.heap);
    if (iterator->position >= units.size()) {
        return false;
    }
    std::size_t at = iterator->position;
    nextCodePoint(units, at);
    const std::u16string_view part = units.substr(iterator->position, at - iterator->position);
    value = Value::of(part.size() == 1 ? runtime.character(part[0]) : makeString(runtime.heap, part));
    iterator->position = static_cast<std::uint32_t>(at);
    return true;
}

void appendRest(Runtime& runtime, ArrayObject* array, Iterator* iterator) {
    Value value;
    while (advance(runtime, iterator, value)) {
        if (array->length == Elements::kNone) {
            runtime.raise(ErrorType::Range, "Invalid array length");
        }
        array->append(runtime.heap, value);
    }
}

// ---------------------------------------------------------------- messages

std::u16string describeValue(Runtime& runtime, Value value) {
    if (value.isObject()) {
        if (value.object()->isFunction()) {
            const KeepScope scope(runtime.heap);
            return std::u16string(toUnits(runtime, functionText(runtime, value.object())));
        }
        return value.object()->isArray() ? u"[object Array]" : u"#<Object>";
    }
    if (value.isString()) {
        const std::u16string_view units = value.string()->view(runtime.heap);
        return u"\"" + std::u16string(units.substr(0, 60)) + (units.size() > 60 ? u"..." : u"") + u"\"";
    }
    return toUtf16(displayed(runtime, value));
}

void raiseUndeclared(Runtime& runtime, const String* name) {
    runtime.raise(ErrorType::Reference, std::u16string(name->units, name->length) + u" is not defined");
}

void raiseUnset(Runtime& runtime, const String* name) {
    runtime.raise(ErrorType::Reference,
                  u"Cannot access '" + std::u16string(name->units, name->length) + u"' before initialization");
}

void raiseConstant(Runtime& runtime) { runtime.raise(ErrorType::Type, "Assignment to constant variable."); }

void raiseFixedGlobal(Runtime& runtime, const String* name) {
    runtime.raise(ErrorType::Type, u"Cannot assign to read only property '" +
                                       std::u16string(name->units, name->length) + u"' of object '#<Object>'");
}

void raiseMisuse(Runtime& runtime, Misuse misuse, std::u16string_view what, Value value) {
    std::u16string text(what);
    switch (misuse) {
        case Misuse::NoFunction: text += u" is not a function"; break;
        case Misuse::NoConstructor: text += u" is not a constructor"; break;
        case Misuse::NotIterable: text += u" is not iterable"; break;
        case Misuse::NoPattern:
            text = u"Cannot destructure '" + text + (value.isNull() ? u"' as it is null." : u"' as it is undefined.");
            break;
    }
    runtime.raise(ErrorType::Type, text);
}

}  // namespace jsteps
