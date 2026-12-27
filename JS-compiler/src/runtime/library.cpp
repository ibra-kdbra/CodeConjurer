#include "runtime/library.h"

#include "base/unicode.h"
#include "runtime/display.h"
#include "runtime/operations.h"

#include <chrono>

namespace jsteps {

NativeFunction* makeFunction(Runtime& runtime, std::string_view name, NativeCode code, std::uint32_t length,
                             bool isConstructor) {
    return runtime.heap.make<NativeFunction>(0, runtime.functionPrototype, code, runtime.heap.atom(name), length,
                                             isConstructor);
}

void addValue(Runtime& runtime, Object* target, std::string_view name, Value value, unsigned limits) {
    target->named.add(runtime.heap, runtime.heap.atom(name), value, limits);
}

void addFunctions(Runtime& runtime, Object* target, std::initializer_list<LibraryFunction> functions) {
    for (const LibraryFunction& item : functions) {
        addValue(runtime, target, item.name, Value::of(makeFunction(runtime, item.name, item.code, item.length)));
    }
}

NativeFunction* addConstructor(Runtime& runtime, std::string_view name, NativeCode code, std::uint32_t length,
                               Object* prototype) {
    NativeFunction* function = makeFunction(runtime, name, code, length, true);
    addValue(runtime, function, "prototype", Value::of(prototype), kHidden | kReadOnly | kPermanent);
    addValue(runtime, prototype, "constructor", Value::of(function));
    addValue(runtime, runtime.globals, name, Value::of(function));
    return function;
}

Value needFunction(Runtime& runtime, Value value) {
    if (!isCallable(value)) {
        raiseMisuse(runtime, Misuse::NoFunction, describeValue(runtime, value), value);
    }
    return value;
}

namespace {

Value consoleLog(Runtime& runtime, NativeCall& call) {
    writeLine(runtime, runtime.output, call.arguments, call.count);
    return Value();
}

Value consoleError(Runtime& runtime, NativeCall& call) {
    runtime.output.flush();  // keeps the order if both go to the same place
    writeLine(runtime, runtime.messages, call.arguments, call.count);
    return Value();
}

Value dateNow(Runtime&, NativeCall&) {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return Value::number(static_cast<double>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count()));
}

Value performanceNow(Runtime&, NativeCall&) {
    static const auto start = std::chrono::steady_clock::now();
    const std::chrono::duration<double, std::milli> passed = std::chrono::steady_clock::now() - start;
    return Value::number(passed.count());
}

}  // namespace

void installLibrary(Runtime& runtime) {
    Heap& heap = runtime.heap;
    runtime.objectPrototype = heap.make<Object>(0, CellKind::Plain, nullptr);
    runtime.functionPrototype = heap.make<NativeFunction>(
        0, runtime.objectPrototype, [](Runtime&, NativeCall&) { return Value(); }, runtime.names.empty, 0, false);
    runtime.globals = heap.make<Object>(0, CellKind::Plain, nullptr);
    constexpr unsigned kFixed = kHidden | kReadOnly | kPermanent;
    addValue(runtime, runtime.globals, "undefined", Value(), kFixed);

    installObjects(runtime);
    installErrors(runtime);
    installNumbers(runtime);
    installStrings(runtime);
    installArrays(runtime);
    installJson(runtime);

    Object* console = runtime.makeObject();
    addFunctions(runtime, console,
                 {{"log", consoleLog, 0},
                  {"info", consoleLog, 0},
                  {"debug", consoleLog, 0},
                  {"error", consoleError, 0},
                  {"warn", consoleError, 0}});
    addValue(runtime, runtime.globals, "console", Value::of(console));
    Object* date = runtime.makeObject();
    addFunctions(runtime, date, {{"now", dateNow, 0}});
    addValue(runtime, runtime.globals, "Date", Value::of(date));
    Object* performance = runtime.makeObject();
    addFunctions(runtime, performance, {{"now", performanceNow, 0}});
    addValue(runtime, runtime.globals, "performance", Value::of(performance));
}

}  // namespace jsteps
