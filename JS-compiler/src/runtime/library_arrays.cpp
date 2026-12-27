#include "base/numbers.h"
#include "runtime/library.h"
#include "runtime/operations.h"
#include "runtime/text_builder.h"

#include <algorithm>
#include <cmath>
#include <numeric>

// Array and its methods. They also work on other objects with a length, for
// example on `arguments`.

namespace jsteps {

namespace {

constexpr std::uint32_t kNone = Elements::kNone;

[[noreturn]] void raiseLength(Runtime& runtime) { runtime.raise(ErrorType::Range, "Invalid array length"); }

// ------------------------------------------------------------------ access

// The list that a method reads from.
struct List {
    List(Runtime& r, const NativeCall& call) : runtime(r), self(toObject(r, call.self)), object(self.object()) {
        const double wanted = lengthOf(r, object);
        if (wanted > 4294967295.0) {
            raiseLength(r);
        }
        length = static_cast<std::uint32_t>(wanted);
    }

    Value get(std::uint32_t index) const {
        const Value value = object->elements.get(index);
        return value.isHole() ? getProperty(runtime, self, {nullptr, index}) : value;
    }
    bool has(std::uint32_t index) const {
        Value ignored;
        return findOwn(runtime, object, {nullptr, index}, ignored);
    }
    // Next index from `index` on that is not a hole, or kNone. Large gaps cost no
    // time.
    std::uint32_t next(std::uint32_t index) const {
        if (object->kind == CellKind::Wrapper) {
            return index < length && has(index) ? index : kNone;
        }
        const std::uint32_t found = object->elements.next(index);
        return found < length ? found : kNone;
    }
    std::uint32_t previous(std::uint32_t index) const {
        if (object->kind == CellKind::Wrapper) {
            return has(index) ? index : kNone;
        }
        return object->elements.previous(index);
    }

    Runtime& runtime;
    Value self;
    Object* object;
    std::uint32_t length;
};

// The array that a method writes to; onAnyList() below takes care that it is one.
ArrayObject* arrayToChange(Runtime& runtime, const NativeCall& call, std::string_view function) {
    if (call.self.object()->frozen) {
        runtime.raise(ErrorType::Type, "Cannot change a frozen array with " + std::string(function));
    }
    return static_cast<ArrayObject*>(call.self.object());
}

// ------------------------------------------------------------- constructor

Value arrayConstructor(Runtime& runtime, NativeCall& call) {
    if (call.count != 1 || !call[0].isNumber()) {
        return Value::of(makeArray(runtime, call.arguments, call.count));
    }
    ArrayObject* array = runtime.makeArray();
    setLength(runtime, array, call[0].number());
    return Value::of(array);
}

Value arrayIsArray(Runtime&, NativeCall& call) {
    return Value::boolean(call[0].isObject() && call[0].object()->isArray());
}

Value arrayOf(Runtime& runtime, NativeCall& call) {
    return Value::of(makeArray(runtime, call.arguments, call.count));
}

Value arrayFrom(Runtime& runtime, NativeCall& call) {
    const bool mapping = !call[1].isUndefined();
    if (mapping) {
        needFunction(runtime, call[1]);
    }
    if (call[0].isNullish()) {
        raiseMisuse(runtime, Misuse::NotIterable, describeValue(runtime, call[0]), call[0]);
    }
    ArrayObject* result = runtime.makeArray();
    const auto add = [&](Value value) {
        const KeepScope round(runtime.heap);
        if (result->length == kNone) {
            raiseLength(runtime);
        }
        if (mapping) {
            value = runtime.call(call[1], call[2], {value, Value::number(result->length)});
        }
        result->append(runtime.heap, value);
    };
    if (Iterator* iterator = iterate(runtime, call[0])) {
        Value value;
        while (advance(runtime, iterator, value)) {
            add(value);
        }
        return Value::of(result);
    }
    NativeCall source{call[0], nullptr, 0, false};
    const List list(runtime, source);
    for (std::uint32_t i = 0; i < list.length; ++i) {
        add(list.get(i));
    }
    return Value::of(result);
}

// -------------------------------------------------------------------- ends

Value push(Runtime& runtime, NativeCall& call) {
    ArrayObject* array = arrayToChange(runtime, call, "push");
    const std::uint32_t fitting = std::min(call.count, kNone - array->length);
    for (std::uint32_t i = 0; i < fitting; ++i) {
        array->append(runtime.heap, call.arguments[i]);
    }
    if (fitting < call.count) {
        // What lies behind the largest index becomes an ordinary property before
        // the length turns out to be impossible.
        for (std::uint32_t i = fitting; i < call.count; ++i) {
            const Value key = Value::number(4294967295.0 + (i - fitting));
            putProperty(runtime, call.self, toKey(runtime, key), call.arguments[i]);
        }
        raiseLength(runtime);
    }
    return Value::number(array->length);
}

Value pop(Runtime& runtime, NativeCall& call) {
    ArrayObject* array = arrayToChange(runtime, call, "pop");
    if (array->length == 0) {
        return Value();
    }
    const std::uint32_t last = array->length - 1;
    const Value value = array->elements.get(last);
    array->elements.remove(runtime.heap, last);
    array->length = last;
    return value.isHole() ? Value() : value;
}

Value shift(Runtime& runtime, NativeCall& call) {
    ArrayObject* array = arrayToChange(runtime, call, "shift");
    if (array->length == 0) {
        return Value();
    }
    const Value value = array->elements.get(0);
    array->elements.move(runtime.heap, 1, -1);
    --array->length;
    return value.isHole() ? Value() : value;
}

Value unshift(Runtime& runtime, NativeCall& call) {
    ArrayObject* array = arrayToChange(runtime, call, "unshift");
    if (call.count > kNone - array->length) {
        raiseLength(runtime);
    }
    if (call.count > 0) {
        array->elements.move(runtime.heap, 0, call.count);
        for (std::uint32_t i = 0; i < call.count; ++i) {
            array->elements.set(runtime.heap, i, call.arguments[i]);
        }
        array->length += call.count;
    }
    return Value::number(array->length);
}

// ------------------------------------------------------------------- parts

// Adds list[from] ... list[to - 1] to the array and keeps the holes.
void appendPart(Runtime& runtime, ArrayObject* array, const List& list, std::uint32_t from, std::uint32_t to) {
    if (to - from > kNone - array->length) {
        raiseLength(runtime);
    }
    for (std::uint32_t at = list.next(from); at < to; at = list.next(at + 1)) {
        array->elements.set(runtime.heap, array->length + (at - from), list.get(at));
    }
    array->length += to - from;
}

Value slice(Runtime& runtime, NativeCall& call) {
    const List list(runtime, call);
    const double from = toPlace(runtime, call[0], list.length, 0);
    const double to = toPlace(runtime, call[1], list.length, list.length);
    ArrayObject* result = runtime.makeArray();
    if (from < to) {
        appendPart(runtime, result, list, static_cast<std::uint32_t>(from), static_cast<std::uint32_t>(to));
    }
    return Value::of(result);
}

Value splice(Runtime& runtime, NativeCall& call) {
    ArrayObject* array = arrayToChange(runtime, call, "splice");
    const double length = array->length;
    const double start = toPlace(runtime, call[0], length, 0);
    const double most = length - start;
    const double removing = call.count == 0   ? 0
                            : call.count == 1 ? most
                                              : std::min(std::max(toWhole(runtime, call[1]), 0.0), most);
    const std::uint32_t adding = call.count > 2 ? call.count - 2 : 0;
    if (length - removing + adding > 4294967295.0) {
        raiseLength(runtime);
    }
    // The conversions may have changed the array.
    array = arrayToChange(runtime, call, "splice");
    const auto first = static_cast<std::uint32_t>(start);
    const auto behind = static_cast<std::uint32_t>(start + removing);
    ArrayObject* removed = runtime.makeArray();
    appendPart(runtime, removed, List(runtime, call), first, behind);
    if (adding != removing) {
        array->elements.move(runtime.heap, behind, static_cast<std::int64_t>(adding) - static_cast<std::int64_t>(removing));
    }
    for (std::uint32_t i = 0; i < adding; ++i) {
        array->elements.set(runtime.heap, first + i, call.arguments[i + 2]);
    }
    array->length = static_cast<std::uint32_t>(length - removing + adding);
    array->elements.truncate(runtime.heap, array->length);
    return Value::of(removed);
}

Value concat(Runtime& runtime, NativeCall& call) {
    ArrayObject* result = runtime.makeArray();
    const auto add = [&](Value value) {
        if (value.isObject() && value.object()->isArray()) {
            const NativeCall part{value, nullptr, 0, false};
            const List list(runtime, part);
            appendPart(runtime, result, list, 0, list.length);
        } else if (result->length == kNone) {
            raiseLength(runtime);
        } else {
            result->append(runtime.heap, value);
        }
    };
    add(toObject(runtime, call.self));
    for (std::uint32_t i = 0; i < call.count; ++i) {
        add(call.arguments[i]);
    }
    return Value::of(result);
}

void flatten(Runtime& runtime, ArrayObject* result, const List& list, double depth) {
    const Runtime::Level level(runtime);
    for (std::uint32_t at = list.next(0); at != kNone; at = list.next(at + 1)) {
        const Value value = list.get(at);
        if (depth >= 1 && value.isObject() && value.object()->isArray()) {
            const NativeCall inner{value, nullptr, 0, false};
            flatten(runtime, result, List(runtime, inner), depth - 1);
        } else if (result->length == kNone) {
            raiseLength(runtime);
        } else {
            result->append(runtime.heap, value);
        }
    }
}

Value flat(Runtime& runtime, NativeCall& call) {
    const List list(runtime, call);
    const double depth = call[0].isUndefined() ? 1 : toWhole(runtime, call[0]);
    ArrayObject* result = runtime.makeArray();
    flatten(runtime, result, list, depth);
    return Value::of(result);
}

Value at(Runtime& runtime, NativeCall& call) {
    const List list(runtime, call);
    double place = toWhole(runtime, call[0]);
    place = place < 0 ? place + list.length : place;
    return place < 0 || place >= list.length ? Value() : list.get(static_cast<std::uint32_t>(place));
}

// -------------------------------------------------------------------- text

// Next index from `index` on that can have a value, or kNone. A hole can have one
// from a prototype.
std::uint32_t nextToJoin(const List& list, std::uint32_t index) {
    for (const Object* above = list.object->prototype; above != nullptr; above = above->prototype) {
        if (above->kind == CellKind::Wrapper || above->elements.next(0) != kNone) {
            return index < list.length ? index : kNone;
        }
    }
    return list.next(index);
}

Value join(Runtime& runtime, NativeCall& call) {
    const List list(runtime, call);
    const std::u16string_view separator = call[0].isUndefined() ? u"," : toUnits(runtime, call[0]);
    // An array that contains itself gives an empty text at the inner place.
    if (!runtime.joining.insert(list.object).second) {
        return Value::of(runtime.names.empty);
    }
    struct Entry {
        ~Entry() { runtime.joining.erase(object); }
        Runtime& runtime;
        const Object* object;
    } const entry{runtime, list.object};
    const Runtime::Level level(runtime);

    TextBuilder out(runtime);
    const auto add = [&](std::uint32_t index) {
        const Value value = list.get(index);
        if (!value.isNullish()) {
            const KeepScope round(runtime.heap);
            out.add(toUnits(runtime, runtime.keep(value)));
        }
    };
    // Between two elements only the separators count, so that large gaps cost no
    // more time than the text is long.
    std::uint32_t done = 0;
    for (std::uint32_t i = nextToJoin(list, 0); i != kNone; i = nextToJoin(list, i + 1)) {
        out.repeat(separator, i - done);
        done = i;
        add(i);
    }
    out.repeat(separator, list.length == 0 ? 0 : list.length - 1 - done);
    return Value::of(out.finish());
}

Value arrayToString(Runtime& runtime, NativeCall& call) {
    const Value self = toObject(runtime, call.self);
    Value method = getProperty(runtime, self, {runtime.heap.atom("join")});
    if (!isCallable(method)) {
        method = getProperty(runtime, Value::of(runtime.objectPrototype), {runtime.heap.atom("toString")});
    }
    return runtime.call(method, self);
}

// ------------------------------------------------------------------ search

Value indexOf(Runtime& runtime, NativeCall& call) {
    const List list(runtime, call);
    const double from = toPlace(runtime, call[1], list.length, 0);
    for (std::uint32_t i = from >= list.length ? kNone : list.next(static_cast<std::uint32_t>(from)); i != kNone;
         i = list.next(i + 1)) {
        if (strictlyEqual(runtime, list.get(i), call[0])) {
            return Value::number(i);
        }
    }
    return Value::number(-1);
}

Value lastIndexOf(Runtime& runtime, NativeCall& call) {
    const List list(runtime, call);
    double from = list.length - 1.0;
    if (call.count > 1) {
        const double given = toWhole(runtime, call[1]);
        from = given < 0 ? given + list.length : std::min(given, from);
    }
    if (from < 0) {
        return Value::number(-1);
    }
    for (std::uint32_t i = list.previous(static_cast<std::uint32_t>(from)); i != kNone;
         i = i == 0 ? kNone : list.previous(i - 1)) {
        if (strictlyEqual(runtime, list.get(i), call[0])) {
            return Value::number(i);
        }
    }
    return Value::number(-1);
}

Value includes(Runtime& runtime, NativeCall& call) {
    const List list(runtime, call);
    const double from = toPlace(runtime, call[1], list.length, 0);
    double expected = from;  // if there is no hole
    for (std::uint32_t i = from >= list.length ? kNone : list.next(static_cast<std::uint32_t>(from)); i != kNone;
         i = list.next(i + 1)) {
        if ((call[0].isUndefined() && i > expected) || sameValueZero(runtime, list.get(i), call[0])) {
            return Value::boolean(true);
        }
        expected = i + 1.0;
    }
    return Value::boolean(call[0].isUndefined() && expected < list.length);
}

// --------------------------------------------------------------- callbacks

// Calls the function of the script for one element.
Value ask(const List& list, const NativeCall& call, Value value, std::uint32_t index) {
    return list.runtime.call(call[0], call[1], {value, Value::number(index), list.self});
}

// Calls it for every element that exists until `use` returns false.
template <class Use>
void forElements(Runtime& runtime, const NativeCall& call, const List& list, Use use) {
    needFunction(runtime, call[0]);
    for (std::uint32_t at = list.next(0); at != kNone; at = list.next(at + 1)) {
        const KeepScope round(runtime.heap);
        const Value value = runtime.keep(list.get(at));
        if (!use(at, value, ask(list, call, value, at))) {
            return;
        }
    }
}

Value forEach(Runtime& runtime, NativeCall& call) {
    forElements(runtime, call, List(runtime, call), [](std::uint32_t, Value, Value) { return true; });
    return Value();
}

Value map(Runtime& runtime, NativeCall& call) {
    const List list(runtime, call);
    ArrayObject* result = runtime.makeArray();
    result->length = list.length;
    forElements(runtime, call, list, [&](std::uint32_t at, Value, Value answer) {
        result->elements.set(runtime.heap, at, answer);
        return true;
    });
    return Value::of(result);
}

Value filter(Runtime& runtime, NativeCall& call) {
    ArrayObject* result = runtime.makeArray();
    forElements(runtime, call, List(runtime, call), [&](std::uint32_t, Value value, Value answer) {
        if (toBoolean(answer)) {
            result->append(runtime.heap, value);
        }
        return true;
    });
    return Value::of(result);
}

Value flatMap(Runtime& runtime, NativeCall& call) {
    ArrayObject* result = runtime.makeArray();
    forElements(runtime, call, List(runtime, call), [&](std::uint32_t, Value, Value answer) {
        if (answer.isObject() && answer.object()->isArray()) {
            const NativeCall inner{answer, nullptr, 0, false};
            flatten(runtime, result, List(runtime, inner), 0);
        } else {
            result->append(runtime.heap, answer);
        }
        return true;
    });
    return Value::of(result);
}

Value some(Runtime& runtime, NativeCall& call) {
    bool found = false;
    forElements(runtime, call, List(runtime, call), [&](std::uint32_t, Value, Value answer) {
        found = toBoolean(answer);
        return !found;
    });
    return Value::boolean(found);
}

Value every(Runtime& runtime, NativeCall& call) {
    bool all = true;
    forElements(runtime, call, List(runtime, call), [&](std::uint32_t, Value, Value answer) {
        all = toBoolean(answer);
        return all;
    });
    return Value::boolean(all);
}

// find and its relatives also look at holes, as undefined.
template <bool wantIndex, bool backwards>
Value find(Runtime& runtime, NativeCall& call) {
    const List list(runtime, call);
    needFunction(runtime, call[0]);
    for (std::uint32_t i = 0; i < list.length; ++i) {
        const std::uint32_t at = backwards ? list.length - 1 - i : i;
        const KeepScope round(runtime.heap);
        const Value value = runtime.keep(list.get(at));
        if (toBoolean(ask(list, call, value, at))) {
            return wantIndex ? Value::number(at) : value;
        }
    }
    return wantIndex ? Value::number(-1) : Value();
}

template <bool fromRight>
Value reduce(Runtime& runtime, NativeCall& call) {
    const List list(runtime, call);
    needFunction(runtime, call[0]);
    std::uint32_t at = list.length == 0 ? kNone : fromRight ? list.previous(list.length - 1) : list.next(0);
    const auto step = [&](std::uint32_t i) {
        if (fromRight) {
            return i == 0 ? kNone : list.previous(i - 1);
        }
        return list.next(i + 1);
    };
    // The result so far has a place where the garbage collection finds it.
    const Places result(runtime.stack, 1);
    if (call.count > 1) {
        result[0] = call[1];
    } else if (at == kNone) {
        runtime.raise(ErrorType::Type, "Reduce of empty array with no initial value");
    } else {
        result[0] = list.get(at);
        at = step(at);
    }
    for (; at != kNone; at = step(at)) {
        const KeepScope round(runtime.heap);
        result[0] = runtime.call(call[0], Value(), {result[0], list.get(at), Value::number(at), list.self});
    }
    return result[0];
}

// ------------------------------------------------------------------- order

Value reverse(Runtime& runtime, NativeCall& call) {
    auto* array = static_cast<ArrayObject*>(call.self.object());
    Elements& elements = array->elements;
    if (array->frozen) {
        // Allowed as long as nothing has to move.
        for (std::uint32_t at = elements.next(0); at != kNone; at = elements.next(at + 1)) {
            if (at != array->length - 1 - at) {
                arrayToChange(runtime, call, "reverse");
            }
        }
        return call.self;
    }
    if (elements.denseCount() == array->length) {
        std::reverse(elements.dense(), elements.dense() + elements.denseCount());
        return call.self;
    }
    std::vector<std::pair<std::uint32_t, Value>> all;
    for (std::uint32_t at = elements.next(0); at != kNone; at = elements.next(at + 1)) {
        all.emplace_back(at, elements.get(at));
    }
    elements.clear(runtime.heap);
    for (auto item = all.rbegin(); item != all.rend(); ++item) {
        elements.set(runtime.heap, array->length - 1 - item->first, item->second);
    }
    return call.self;
}

// Brings 0 ... count-1 into the order in which `before(a, b)` says whether b has
// to stand before a. Equal ones keep their order. The number of comparisons is
// limited whatever the answers are.
template <class Before>
std::vector<std::uint32_t> mergeSort(std::uint32_t count, Before isBehind) {
    std::vector<std::uint32_t> order(count);
    std::iota(order.begin(), order.end(), 0);
    std::vector<std::uint32_t> merged(count);
    for (std::uint64_t width = 1; width < count; width *= 2) {
        for (std::uint64_t start = 0; start < count; start += 2 * width) {
            const std::uint64_t middle = std::min<std::uint64_t>(start + width, count);
            const std::uint64_t end = std::min<std::uint64_t>(start + 2 * width, count);
            std::uint64_t left = start;
            std::uint64_t right = middle;
            // Two parts that already follow each other need one comparison.
            const bool sorted = right == end || !isBehind(order[middle - 1], order[middle]);
            const bool single = end - start == 2;  // then everything is known
            for (std::uint64_t at = start; at < end; ++at) {
                const bool takeRight =
                    !sorted && right < end && (left == middle || single || isBehind(order[left], order[right]));
                merged[at] = sorted ? order[at] : takeRight ? order[right++] : order[left++];
            }
        }
        order.swap(merged);
    }
    return order;
}

Value sort(Runtime& runtime, NativeCall& call) {
    if (!call[0].isUndefined() && !isCallable(call[0])) {
        runtime.raise(ErrorType::Type, "The comparison function must be either a function or undefined");
    }
    auto* array = static_cast<ArrayObject*>(call.self.object());
    const std::uint32_t length = array->length;
    // The script may change the array while it compares, so a copy is sorted.
    // undefined and holes go to the end without being compared.
    std::uint32_t count = 0;
    std::uint32_t missing = 0;
    const auto forAll = [&](auto use) {
        for (std::uint32_t at = array->elements.next(0); at != kNone; at = array->elements.next(at + 1)) {
            use(array->elements.get(at));
        }
    };
    forAll([&](Value value) { ++(value.isUndefined() ? missing : count); });
    const Places items(runtime.stack, count);
    std::uint32_t filled = 0;
    forAll([&](Value value) {
        if (!value.isUndefined()) {
            items[filled++] = value;
        }
    });

    std::vector<std::uint32_t> order(count);
    if (!call[0].isUndefined()) {
        order = mergeSort(count, [&](std::uint32_t left, std::uint32_t right) {
            const KeepScope round(runtime.heap);
            // Functions that only answer true or false are a common mistake. In
            // this order they give the same result as in node.
            return toNumber(runtime, runtime.call(call[0], Value(), {items[right], items[left]})) < 0;
        });
    } else if (count > 1) {  // nothing is converted if there is nothing to compare
        const Places texts(runtime.stack, count);
        std::vector<std::u16string_view> views;
        for (std::uint32_t i = 0; i < count; ++i) {
            const KeepScope round(runtime.heap);
            String* text = toText(runtime, items[i]);
            texts[i] = Value::of(text);
            views.push_back(text->view(runtime.heap));
        }
        order = mergeSort(count, [&](std::uint32_t left, std::uint32_t right) { return views[left] > views[right]; });
    }

    if (count + missing == 0) {
        return call.self;
    }
    arrayToChange(runtime, call, "sort");
    if (array->length <= length) {
        array->elements.truncate(runtime.heap, 0);
        array->elements.reserve(runtime.heap, count + missing);
    } else {
        // Something was added while sorting; that stays where it is.
        for (std::uint32_t at = array->elements.next(0); at < length; at = array->elements.next(at + 1)) {
            array->elements.remove(runtime.heap, at);
        }
    }
    for (std::uint32_t i = 0; i < count + missing; ++i) {
        array->elements.set(runtime.heap, i, i < count ? items[order[i]] : Value());
    }
    array->length = std::max(array->length, count + missing);
    return call.self;
}

Value fill(Runtime& runtime, NativeCall& call) {
    const double length = static_cast<ArrayObject*>(call.self.object())->length;
    const double from = toPlace(runtime, call[1], length, 0);
    const double to = toPlace(runtime, call[2], length, length);
    if (from >= to) {
        return call.self;
    }
    ArrayObject* array = arrayToChange(runtime, call, "fill");
    for (double i = from; i < to; ++i) {
        defineProperty(runtime, array, {nullptr, static_cast<std::uint32_t>(i)}, call[0]);
    }
    return call.self;
}

// Lets a method that changes an array work on any object with a length: the
// method gets a copy, and what it did to the copy is done to the object.
enum class Changes { SomeElements, AllElements, ElementsAndLength };
template <Value (*method)(Runtime&, NativeCall&), Changes changes = Changes::ElementsAndLength>
Value onAnyList(Runtime& runtime, NativeCall& call) {
    if (call.self.isObject() && call.self.object()->isArray()) {
        return method(runtime, call);
    }
    const List list(runtime, call);
    ArrayObject* copy = runtime.makeArray();
    appendPart(runtime, copy, list, 0, list.length);
    NativeCall inner{Value::of(copy), call.arguments, call.count, false};
    const Value result = runtime.keep(method(runtime, inner));

    for (std::uint32_t at = list.next(0); at != kNone; at = list.next(at + 1)) {
        if (copy->elements.get(at).isHole()) {
            deleteProperty(runtime, list.self, {nullptr, at});
        }
    }
    for (std::uint32_t at = copy->elements.next(0); at != kNone; at = copy->elements.next(at + 1)) {
        const Value value = copy->elements.get(at);
        if (changes == Changes::AllElements || !list.has(at) || !strictlyEqual(runtime, list.get(at), value)) {
            putProperty(runtime, list.self, {nullptr, at}, value);
        }
    }
    if (changes == Changes::ElementsAndLength) {
        putProperty(runtime, list.self, {runtime.names.length}, Value::number(copy->length));
    }
    return result.isObject() && result.object() == copy ? list.self : result;
}

}  // namespace

void installArrays(Runtime& runtime) {
    // The prototype of arrays is itself an array, as the standard says.
    runtime.arrayPrototype = runtime.heap.make<ArrayObject>(0, runtime.objectPrototype);
    addFunctions(runtime, runtime.arrayPrototype,
                 {{"at", at, 1},
                  {"concat", concat, 1},
                  {"every", every, 1},
                  {"fill", onAnyList<fill, Changes::SomeElements>, 1},
                  {"filter", filter, 1},
                  {"find", find<false, false>, 1},
                  {"findIndex", find<true, false>, 1},
                  {"findLast", find<false, true>, 1},
                  {"findLastIndex", find<true, true>, 1},
                  {"flat", flat, 0},
                  {"flatMap", flatMap, 1},
                  {"forEach", forEach, 1},
                  {"includes", includes, 1},
                  {"indexOf", indexOf, 1},
                  {"join", join, 1},
                  {"lastIndexOf", lastIndexOf, 1},
                  {"map", map, 1},
                  {"pop", onAnyList<pop>, 0},
                  {"push", onAnyList<push>, 1},
                  {"reduce", reduce<false>, 1},
                  {"reduceRight", reduce<true>, 1},
                  {"reverse", onAnyList<reverse, Changes::SomeElements>, 0},
                  {"shift", onAnyList<shift>, 0},
                  {"slice", slice, 2},
                  {"some", some, 1},
                  {"sort", onAnyList<sort, Changes::AllElements>, 1},
                  {"splice", onAnyList<splice>, 2},
                  {"toString", arrayToString, 0},
                  {"unshift", onAnyList<unshift>, 1}});
    Object* array = addConstructor(runtime, "Array", arrayConstructor, 1, runtime.arrayPrototype);
    addFunctions(runtime, array, {{"isArray", arrayIsArray, 1}, {"of", arrayOf, 0}, {"from", arrayFrom, 1}});
}

}  // namespace jsteps
