#include "runtime/runtime.h"

#include "base/fault.h"
#include "base/numbers.h"
#include "base/source.h"
#include "base/unicode.h"
#include "runtime/display.h"
#include "runtime/library.h"
#include "runtime/operations.h"

#include <chrono>

namespace jsteps {

// --------------------------------------------------------------- ValueStack

ValueStack::~ValueStack() = default;

void ValueStack::addSegment(std::size_t count) {
    if (!segments_.empty()) {
        segments_.back().used = used_;
    }
    if (spare_.values != nullptr && spare_.size >= count) {
        segments_.push_back(std::move(spare_));
        spare_ = {};
    } else {
        const std::size_t size = count > kSegment ? count : kSegment;
        heap_.charge(size * sizeof(Value));
        segments_.push_back({std::make_unique<Value[]>(size), size, 0});
    }
    top_ = segments_.back().values.get();
    room_ = segments_.back().size;
    used_ = 0;
}

void ValueStack::dropSegment() {
    if (spare_.values != nullptr) {
        heap_.discharge(spare_.size * sizeof(Value));
    }
    spare_ = std::move(segments_.back());
    segments_.pop_back();
    top_ = segments_.back().values.get();
    room_ = segments_.back().size;
    used_ = segments_.back().used;
}

void ValueStack::markRoots(Marker& marker) const {
    for (std::size_t i = 0; i < segments_.size(); ++i) {
        const Segment& segment = segments_[i];
        const std::size_t used = i + 1 == segments_.size() ? used_ : segment.used;
        for (std::size_t at = 0; at < used; ++at) {
            marker.mark(segment.values[at]);
        }
    }
}

// ------------------------------------------------------------------ Runtime

Runtime::Runtime(const RunOptions& wanted, Output& out, Output& err)
    : options(wanted), output(out), messages(err), heap(wanted.maxMemory), randomState_(wanted.seed) {
    if (!wanted.hasSeed) {
        randomState_ = static_cast<std::uint64_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    }
    // Nothing is collected before the constructor has ended.
    names.empty = pinned("");
    names.length = pinned("length");
    names.prototype = pinned("prototype");
    names.constructor = pinned("constructor");
    names.name = pinned("name");
    names.message = pinned("message");
    names.cause = pinned("cause");
    names.toString = pinned("toString");
    names.valueOf = pinned("valueOf");
    names.toJson = pinned("toJSON");
    names.undefined = pinned("undefined");
    names.null = pinned("null");
    names.trueText = pinned("true");
    names.falseText = pinned("false");
    names.typeNumber = pinned("number");
    names.typeString = pinned("string");
    names.typeBoolean = pinned("boolean");
    names.typeObject = pinned("object");
    names.typeFunction = pinned("function");
    for (unsigned unit = 0; unit < 256; ++unit) {
        const char16_t text = static_cast<char16_t>(unit);
        characters_[unit] = heap.atom(std::u16string_view(&text, 1));
        pinned_.push_back(characters_[unit]);
    }
    installLibrary(*this);
    if (options.collectAlways) {
        heap.collectAlways();
    }
}

String* Runtime::pinned(std::string_view text) {
    pinned_.push_back(heap.atom(text));
    return pinned_.back();
}

void Runtime::markRoots(Marker& marker) {
    stack.markRoots(marker);
    if (engine != nullptr) {
        engine->markRoots(marker);
    }
    for (String* text : pinned_) {
        marker.mark(text);
    }
    for (Object* prototype : errorPrototypes) {
        marker.mark(prototype);
    }
    marker.mark(objectPrototype);
    marker.mark(functionPrototype);
    marker.mark(arrayPrototype);
    marker.mark(stringPrototype);
    marker.mark(numberPrototype);
    marker.mark(booleanPrototype);
    marker.mark(globals);
}

Value Runtime::callNative(const NativeFunction& callee, Value self, const Value* arguments, std::uint32_t count,
                          bool constructing) {
    if (nativeStack.nearlyFull()) {
        tooDeep();
    }
    const KeepScope scope(heap);
    NativeCall call{self, arguments, count, constructing};
    return callee.code(*this, call);
}

Value Runtime::call(Value callee, Value self, const Value* arguments, std::uint32_t count) {
    // C++ functions pass values that may be known to nobody else.
    const Places places(stack, std::size_t{count} + 2);
    places[0] = callee;
    places[1] = self;
    std::copy(arguments, arguments + count, places.data() + 2);
    if (!isCallable(callee)) {
        raiseMisuse(*this, Misuse::NoFunction, describeValue(*this, callee), callee);
    }
    Value result;
    switch (callee.object()->kind) {
        case CellKind::Closure:
            result = engine->call(*static_cast<Closure*>(callee.object()), self, places.data() + 2, count, false);
            break;
        case CellKind::Native:
            result = callNative(*static_cast<NativeFunction*>(callee.object()), self, places.data() + 2, count, false);
            break;
        default: {
            const auto& bound = *static_cast<BoundFunction*>(callee.object());
            const Level level(*this);
            const std::size_t first = bound.arguments.size();
            const Places all(stack, first + count);
            std::copy(bound.arguments.begin(), bound.arguments.end(), all.data());
            std::copy(arguments, arguments + count, all.data() + first);
            result = call(bound.target, bound.self, all.data(), static_cast<std::uint32_t>(first + count));
            break;
        }
    }
    return keep(result);
}

bool isConstructor(Value value) {
    // A script can bind the result of bind() as often as it likes.
    while (value.isObject() && value.object()->kind == CellKind::Bound) {
        value = static_cast<BoundFunction*>(value.object())->target;
    }
    if (!value.isObject()) {
        return false;
    }
    switch (value.object()->kind) {
        case CellKind::Closure: return static_cast<Closure*>(value.object())->info->constructs;
        case CellKind::Native: return static_cast<NativeFunction*>(value.object())->constructs;
        default: return false;
    }
}

Value Runtime::makeInstance(Value constructor) {
    const Value prototype = getProperty(*this, constructor, {names.prototype});
    Object* above = prototype.isObject() ? prototype.object() : objectPrototype;
    return Value::of(heap.make<Object>(0, CellKind::Plain, above));
}

Value Runtime::construct(Value callee, const Value* arguments, std::uint32_t count) {
    Object* function = callee.object();
    if (function->kind == CellKind::Native) {
        return callNative(*static_cast<NativeFunction*>(function), Value(), arguments, count, true);
    }
    if (function->kind == CellKind::Bound) {
        const auto& bound = *static_cast<BoundFunction*>(function);
        const Level level(*this);
        const std::size_t first = bound.arguments.size();
        const Places all(stack, first + count);
        std::copy(bound.arguments.begin(), bound.arguments.end(), all.data());
        std::copy(arguments, arguments + count, all.data() + first);
        return construct(bound.target, all.data(), static_cast<std::uint32_t>(first + count));
    }
    const Places self(stack, 1);
    self[0] = makeInstance(callee);
    return engine->call(*static_cast<Closure*>(function), self[0], arguments, count, true);
}

// ------------------------------------------------------------------- errors

void Runtime::captureCalls(Trace& trace) {
    engine->capture(trace);
    heap.charge(trace.charged());
}

ErrorObject* Runtime::makeError(ErrorType type, Value message) {
    auto* error = heap.make<ErrorObject>(0, errorPrototypes[static_cast<std::size_t>(type)]);
    if (engine != nullptr) {
        captureCalls(error->trace);
    }
    if (!message.isUndefined()) {
        error->named.add(heap, names.message, message, kHidden);
    }
    return error;
}

void Runtime::raise(ErrorType type, std::u16string_view message) {
    const KeepScope scope(heap);
    ErrorObject* error = makeError(type, Value::of(makeString(heap, message)));
    throw ScriptThrow(heap.make<Thrown>(0, Value::of(error)));
}

void Runtime::raise(ErrorType type, std::string_view message) { raise(type, toUtf16(message)); }

Thrown* Runtime::makeThrown(Value value) {
    auto* thrown = heap.make<Thrown>(0, value);
    if (!(value.isObject() && value.object()->kind == CellKind::Error)) {
        captureCalls(thrown->trace);
    }
    return thrown;
}

void Runtime::tooDeep() { raise(ErrorType::Range, "Maximum call stack size exceeded"); }

void Runtime::tooManySteps() {
    throw LimitReached("the script was stopped after " + std::to_string(options.maxSteps) + " steps");
}

// ------------------------------------------------------------------- others

String* Runtime::character(char16_t unit) {
    return unit < 256 ? characters_[unit] : makeString(heap, std::u16string_view(&unit, 1));
}

String* Runtime::numberText(double value) {
    if (value >= 0 && value <= 9 && value == static_cast<int>(value)) {
        return characters_['0' + static_cast<int>(value)];
    }
    return makeString(heap, numberToText(value));
}

// The generator SplitMix64: a sum that grows by a constant, with its bits mixed.
double Runtime::random() {
    randomState_ += 0x9E3779B97F4A7C15u;
    std::uint64_t bits = randomState_;
    bits = (bits ^ (bits >> 30)) * 0xBF58476D1CE4E5B9u;
    bits = (bits ^ (bits >> 27)) * 0x94D049BB133111EBu;
    bits ^= bits >> 31;
    return static_cast<double>(bits >> 11) / 9007199254740992.0;
}

// ------------------------------------------------------------------- report

namespace {

// Writes name and text of an error. Script code must not run any more here.
void writeTitle(Runtime& runtime, Value value, Output& out) {
    const auto write = [&](Value part) {
        if (part.isString()) {
            writeText(out, part.string()->view(runtime.heap));
        } else {
            out.write(displayed(runtime, part));
        }
    };
    if (!(value.isObject() && value.object()->kind == CellKind::Error)) {
        out.write("uncaught exception: ");
        write(value);
        return;
    }
    const auto partOf = [&](String* key) { return getProperty(runtime, value, {key}); };
    const auto isEmpty = [](Value part) { return part.isString() && part.string()->length == 0; };
    const Value name = partOf(runtime.names.name);
    const Value text = partOf(runtime.names.message);
    write(name);
    out.write(isEmpty(name) || isEmpty(text) ? "" : ": ");
    write(text);
}

std::string placeText(const std::string& source, Position at) {
    return at.known() ? source + ":" + std::to_string(at.line) + ":" + std::to_string(at.column) : source;
}

}  // namespace

void reportUncaught(Runtime& runtime, const Thrown& thrown, const std::string& sourceName, const SourceText* source,
                    Output& messages) {
    const KeepScope scope(runtime.heap);
    const bool isError = thrown.value.isObject() && thrown.value.object()->kind == CellKind::Error;
    const Trace& trace = isError ? static_cast<const ErrorObject*>(thrown.value.object())->trace : thrown.trace;
    const Position at = trace.calls.empty() ? Position{} : trace.calls.front().at;

    messages.write(placeText(sourceName, at) + ": ");
    writeTitle(runtime, thrown.value, messages);
    std::string out = "\n";
    if (source != nullptr) {
        out += source->excerpt(at);
    }
    for (std::size_t i = 0; i < trace.calls.size(); ++i) {
        if (trace.omitted != 0 && i == Trace::kShown / 2) {
            out += "    ... " + std::to_string(trace.omitted) + " more calls\n";
        }
        const Trace::Call& call = trace.calls[i];
        const String* name = call.function->name;
        out += "    in ";
        if (name == nullptr || name->length == 0) {
            out += "(anonymous function)";
        } else {
            messages.write(out);
            out.clear();
            writeText(messages, {name->units, name->length});
        }
        // Assembly text written by hand may know no positions.
        out += call.at.known() ? " at " + placeText(sourceName, call.at) + "\n" : "\n";
    }
    messages.write(out);
}

}  // namespace jsteps
