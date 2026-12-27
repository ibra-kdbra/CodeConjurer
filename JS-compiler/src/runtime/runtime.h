#pragma once

#include "base/budget.h"
#include "base/native_stack.h"
#include "base/output.h"
#include "runtime/object.h"

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace jsteps {

struct RunOptions {
    std::uint32_t maxCallDepth = 10000;
    std::uint64_t maxSteps = 0;  // 0: no limit
    std::size_t maxMemory = kDefaultMemory;
    bool trace = false;
    bool hasSeed = false;  // of Math.random
    std::uint64_t seed = 0;
    bool collectAlways = false;  // for tests, see Heap::collectAlways
};

// Memory for values that are in use: registers, arguments, intermediate results.
// Places keep their address, because more memory comes in further segments.
class ValueStack {
public:
    explicit ValueStack(Heap& heap) : heap_(heap) { addSegment(kSegment); }
    ~ValueStack();

    struct Mark {
        std::size_t segment;
        std::size_t used;
    };
    Mark mark() const { return {segments_.size() - 1, used_}; }

    // `count` places next to each other, all undefined.
    Value* take(std::size_t count) {
        if (room_ - used_ < count) {
            addSegment(count);
        }
        Value* first = top_ + used_;
        for (std::size_t i = 0; i < count; ++i) {
            first[i] = Value();
        }
        used_ += count;
        return first;
    }
    // Gives back everything that was taken since the mark.
    void release(Mark mark) {
        while (segments_.size() - 1 > mark.segment) {
            dropSegment();
        }
        used_ = mark.used;
    }

    void markRoots(Marker& marker) const;

private:
    static constexpr std::size_t kSegment = 32 * 1024;
    struct Segment {
        std::unique_ptr<Value[]> values;
        std::size_t size;
        std::size_t used;  // of all but the last one
    };

    void addSegment(std::size_t count);
    void dropSegment();

    Heap& heap_;
    std::vector<Segment> segments_;
    Segment spare_{};  // so that calls at the border do not allocate each time
    Value* top_ = nullptr;
    std::size_t used_ = 0;
    std::size_t room_ = 0;
};

// Places on the value stack for as long as the object exists.
class Places {
public:
    Places(ValueStack& stack, std::size_t count) : stack_(stack), mark_(stack.mark()), first_(stack.take(count)) {}
    ~Places() { stack_.release(mark_); }
    Places(const Places&) = delete;
    Places& operator=(const Places&) = delete;

    Value& operator[](std::size_t i) const { return first_[i]; }
    Value* data() const { return first_; }

private:
    ValueStack& stack_;
    ValueStack::Mark mark_;
    Value* first_;
};

// An exception of the script on its way through C++ functions.
class ScriptThrow {
public:
    explicit ScriptThrow(Thrown* what) : thrown(what) {}
    Thrown* thrown;
};

// One of the two ways to execute functions of the script.
class Engine : public RootSource {
public:
    // `self` and the arguments must be known to the garbage collection. With
    // `constructing` the result is `self` unless the function returns an object.
    virtual Value call(Closure& callee, Value self, const Value* arguments, std::uint32_t count,
                       bool constructing) = 0;
    // Writes down the active calls.
    virtual void capture(Trace& trace) const = 0;
};

// What a function of the library gets.
struct NativeCall {
    Value self;
    const Value* arguments;
    std::uint32_t count;
    bool constructing;

    Value operator[](std::uint32_t i) const { return i < count ? arguments[i] : Value(); }
};

enum class ErrorType : std::uint8_t { Error, Type, Range, Reference, Syntax };
constexpr std::size_t kErrorTypes = 5;

// Everything that exists while a script runs, whatever engine executes it.
class Runtime : public RootSource {
public:
    Runtime(const RunOptions& options, Output& output, Output& messages);
    ~Runtime() override = default;

    // Calls any value. TypeError if it is no function; `describe` in the engines
    // gives better messages, so they check before.
    Value call(Value callee, Value self, const Value* arguments, std::uint32_t count);
    Value call(Value callee, Value self, std::initializer_list<Value> arguments = {}) {
        return call(callee, self, arguments.begin(), static_cast<std::uint32_t>(arguments.size()));
    }
    // new callee(arguments...). The callee must be a constructor, see isConstructor.
    Value construct(Value callee, const Value* arguments, std::uint32_t count);
    // The empty object that `new` passes to a function of the script as `this`.
    Value makeInstance(Value constructor);
    Value callNative(const NativeFunction& callee, Value self, const Value* arguments, std::uint32_t count,
                     bool constructing);

    // For values that C++ code took out of an object and uses again after script
    // code has run. They are kept until the end of the current KeepScope.
    Value keep(Value value) {
        heap.keep(value);
        return value;
    }

    // Releases what is not needed any more if it is time for that. Only allowed
    // where no C++ variable holds a cell that is not known in other ways.
    void safePoint() {
        if (heap.due()) {
            heap.collect(*this);
        }
    }

    // Counts one level of calls, or of nested values that are worked on.
    class Level {
    public:
        explicit Level(Runtime& runtime) : runtime_(runtime) {
            if (runtime.depth_ >= runtime.options.maxCallDepth || runtime.nativeStack.nearlyFull()) {
                runtime.tooDeep();
            }
            ++runtime.depth_;
        }
        ~Level() { --runtime_.depth_; }
        Level(const Level&) = delete;
        Level& operator=(const Level&) = delete;

    private:
        Runtime& runtime_;
    };
    // The same for an engine that does not use the C++ stack for its calls.
    void enterCall() {
        if (depth_ >= options.maxCallDepth) {
            tooDeep();
        }
        ++depth_;
    }
    void leaveCall() { --depth_; }

    void countSteps(std::uint64_t count) {
        if (options.maxSteps != 0 && (steps_ += count) > options.maxSteps) {
            tooManySteps();
        }
    }

    // Errors of the script.
    [[noreturn]] void raise(ErrorType type, std::u16string_view message);
    [[noreturn]] void raise(ErrorType type, std::string_view message);
    [[noreturn]] void raiseValue(Value value) { throw ScriptThrow(makeThrown(value)); }
    Thrown* makeThrown(Value value);
    ErrorObject* makeError(ErrorType type, Value message);
    // Remembers the active calls. The cell that owns the list gives the memory back.
    void captureCalls(Trace& trace);

    // Objects and texts.
    Object* makeObject() { return heap.make<Object>(0, CellKind::Plain, objectPrototype); }
    ArrayObject* makeArray() { return heap.make<ArrayObject>(0, arrayPrototype); }
    Closure* makeClosure(const FunctionInfo* info, ScopeCell* scope, Value self) {
        return heap.make<Closure>(0, functionPrototype, info, scope, self);
    }
    String* character(char16_t unit);
    String* numberText(double value);

    double random();
    void markRoots(Marker& marker) override;

    RunOptions options;
    Output& output;
    Output& messages;
    Heap heap;
    ValueStack stack{heap};
    StackGuard nativeStack;
    Engine* engine = nullptr;

    // Often used keys.
    struct Names {
        String *empty, *length, *prototype, *constructor, *name, *message, *cause, *toString, *valueOf, *toJson;
        String *undefined, *null, *trueText, *falseText;
        String *typeNumber, *typeString, *typeBoolean, *typeObject, *typeFunction;
    } names{};

    Object* objectPrototype = nullptr;
    Object* functionPrototype = nullptr;
    Object* arrayPrototype = nullptr;
    Object* stringPrototype = nullptr;
    Object* numberPrototype = nullptr;
    Object* booleanPrototype = nullptr;
    Object* errorPrototypes[kErrorTypes] = {};
    // Names that no declaration of the script provides are looked up here. The
    // list does not change while a script runs, only the values can.
    Object* globals = nullptr;
    // Arrays whose join() is running, to notice those that contain themselves.
    std::unordered_set<const Object*> joining;

private:
    [[noreturn]] void tooDeep();
    [[noreturn]] void tooManySteps();

    String* pinned(std::string_view text);

    std::uint32_t depth_ = 0;
    std::uint64_t steps_ = 0;
    std::uint64_t randomState_;
    String* characters_[256] = {};
    std::vector<String*> pinned_;  // never released
};

bool isConstructor(Value value);

// Reports an exception that nobody caught: position, name, text, source line if
// `source` is given, and the active calls.
class SourceText;
void reportUncaught(Runtime& runtime, const Thrown& thrown, const std::string& sourceName, const SourceText* source,
                    Output& messages);

}  // namespace jsteps
