#pragma once

#include "base/position.h"
#include "runtime/heap.h"
#include "runtime/string.h"

#include <cstdint>
#include <map>
#include <memory>
#include <vector>

namespace jsteps {

class Runtime;

// ---------------------------------------------------------------- properties

// What a property does not allow. An ordinary one has none of these.
enum PropertyLimits : unsigned {
    kOrdinary = 0,
    kHidden = 1,     // not listed by for-in, Object.keys and the like
    kReadOnly = 2,   // cannot be written
    kPermanent = 4,  // cannot be deleted
};

// Key of a property: an array index or an atom.
struct Key {
    String* name = nullptr;  // null for an index
    std::uint32_t index = 0;

    bool isIndex() const { return name == nullptr; }
};

struct NamedValue {
    std::uintptr_t keyAndLimits;
    Value value;

    String* key() const { return reinterpret_cast<String*>(keyAndLimits & ~std::uintptr_t{7}); }
    unsigned limits() const { return static_cast<unsigned>(keyAndLimits & 7); }
    bool has(const String* atom) const {
        return (keyAndLimits & ~std::uintptr_t{7}) == reinterpret_cast<std::uintptr_t>(atom);
    }
};

// Named properties in the order in which they were added. Few of them are
// searched one by one, more of them through a hash table.
class PropertyTable {
public:
    NamedValue* find(const String* atom) const {
        if (buckets_ != nullptr) {
            return findHashed(atom);
        }
        for (std::uint32_t i = 0; i < used_; ++i) {
            if (list_[i].has(atom)) {
                return &list_[i];
            }
        }
        return nullptr;
    }
    // The key must not be there yet.
    void add(Heap& heap, String* atom, Value value, unsigned limits);
    void remove(Heap& heap, NamedValue* property);

    // Places in the list; deleted ones have no key.
    std::uint32_t used() const { return used_; }
    std::uint32_t count() const { return count_; }
    NamedValue& at(std::uint32_t place) const { return list_[place]; }

    void trace(Marker& marker) const;
    void clear(Heap& heap);

private:
    NamedValue* findHashed(const String* atom) const;
    void rebuild(Heap& heap, std::uint32_t capacity);
    void enter(std::uint32_t place);
    static std::size_t bytesFor(std::uint32_t capacity);

    NamedValue* list_ = nullptr;
    std::uint32_t* buckets_ = nullptr;  // twice as many as the capacity, behind the list
    std::uint32_t used_ = 0;
    std::uint32_t count_ = 0;
    std::uint32_t capacity_ = 0;
};

// Values under array indexes. They stand next to each other in one block as long
// as that takes no more memory than a sorted map, which is used otherwise; so the
// memory follows the number of values and not the largest index.
class Elements {
public:
    static constexpr std::uint32_t kNone = 0xFFFFFFFF;

    // A hole if there is no such element.
    Value get(std::uint32_t index) const {
        if (index < count_) {
            return dense_[index];
        }
        return sparse_ == nullptr ? Value::hole() : getSparse(index);
    }
    bool has(std::uint32_t index) const { return !get(index).isHole(); }
    void set(Heap& heap, std::uint32_t index, Value value);
    void remove(Heap& heap, std::uint32_t index);
    // Smallest index of an element that is not below `from`, or kNone.
    std::uint32_t next(std::uint32_t from) const;
    // Largest index of an element that is not above `from`, or kNone.
    std::uint32_t previous(std::uint32_t from) const;
    // Removes all elements from `length` on.
    void truncate(Heap& heap, std::uint32_t length);
    // Moves all elements from `from` on by `distance` places to the right, or
    // to the left for a negative one, where they replace what was there.
    void move(Heap& heap, std::uint32_t from, std::int64_t distance);
    std::size_t count() const;

    // The first values that stand next to each other in memory.
    Value* dense() const { return dense_; }
    std::uint32_t denseCount() const { return count_; }
    void reserve(Heap& heap, std::uint32_t capacity);

    void trace(Marker& marker) const;
    void clear(Heap& heap);

private:
    using Map = std::map<std::uint32_t, Value>;
    static constexpr std::size_t kNodeBytes = 64;
    static constexpr std::uint32_t kPlacesPerNode = kNodeBytes / sizeof(Value);
    static constexpr std::uint32_t kSmallBlock = 1024;  // so few places are not worth any effort

    Value getSparse(std::uint32_t index) const;
    void toSparse(Heap& heap);
    void setSparse(Heap& heap, std::uint32_t index, Value value);
    void shrink(Heap& heap);

    // dense_ points `skipped_` places behind the start of the allocated memory:
    // removing the first element only moves this start.
    Value* dense_ = nullptr;
    std::uint32_t count_ = 0;
    std::uint32_t capacity_ = 0;
    std::uint32_t skipped_ = 0;
    Map* sparse_ = nullptr;
};

// ------------------------------------------------------------------- objects

struct Object : Cell {
    Object(CellKind objectKind, Object* above) : Cell(objectKind), prototype(above) {}

    Object* prototype;
    PropertyTable named;
    Elements elements;

    bool isArray() const { return kind == CellKind::Array; }
    bool isFunction() const { return kind >= CellKind::Native; }

    void trace(Marker& marker) const;
    void clear(Heap& heap);
};

struct ArrayObject : Object {
    explicit ArrayObject(Object* above) : Object(CellKind::Array, above) {}

    std::uint32_t length = 0;

    void append(Heap& heap, Value value) { elements.set(heap, length, value), ++length; }
};

struct Wrapper : Object {
    Wrapper(Object* above, Value value) : Object(CellKind::Wrapper, above), primitive(value) {}

    Value primitive;
};

// ----------------------------------------------------------------- functions

struct NativeCall;
using NativeCode = Value (*)(Runtime&, NativeCall&);

// Common to all functions. `name` and `length` are properties that scripts can
// only read or delete.
struct FunctionObject : Object {
    using Object::Object;

    bool nameDeleted = false;
    bool lengthDeleted = false;
};

struct NativeFunction : FunctionObject {
    NativeFunction(Object* above, NativeCode run, String* text, std::uint32_t parameters, bool isConstructor)
        : FunctionObject(CellKind::Native, above), code(run), name(text), length(parameters), constructs(isConstructor) {}

    NativeCode code;
    String* name;
    std::uint32_t length;
    bool constructs;

    void trace(Marker& marker) const;
};

// What an engine knows about a function of the script.
struct FunctionInfo {
    String* name = nullptr;  // null for a function without a name
    std::uint32_t length = 0;
    bool constructs = false;
    bool isArrow = false;
    const void* code = nullptr;  // of the engine
};

struct ScopeCell;

struct Closure : FunctionObject {
    Closure(Object* above, const FunctionInfo* about, ScopeCell* outside, Value outerThis)
        : FunctionObject(CellKind::Closure, above), info(about), scope(outside), self(outerThis) {}

    const FunctionInfo* info;
    ScopeCell* scope;
    Value self;               // arrow functions: `this` of the place where they were made
    String* name = nullptr;   // if it was only known when the function was made
    bool hasPrototype = false;  // made when somebody asks for it

    void trace(Marker& marker) const;
};

struct BoundFunction : FunctionObject {
    BoundFunction(Object* above, Value function, Value firstThis)
        : FunctionObject(CellKind::Bound, above), target(function), self(firstThis) {}

    Value target;
    Value self;
    std::vector<Value> arguments;
    String* name = nullptr;
    double length = 0;

    std::size_t charged() const { return arguments.capacity() * sizeof(Value); }
    void trace(Marker& marker) const;
};

// Variables that functions made in this scope can still use when it was left.
struct ScopeCell : Cell {
    ScopeCell(ScopeCell* outside, std::uint32_t places) : Cell(CellKind::Scope), outer(outside), count(places) {
        for (std::uint32_t i = 0; i < places; ++i) {
            new (slots() + i) Value();
        }
    }

    ScopeCell* outer;
    std::uint32_t count;

    Value* slots() { return reinterpret_cast<Value*>(this + 1); }
    void trace(Marker& marker);
};

ScopeCell* makeScope(Heap& heap, ScopeCell* outer, std::uint32_t count);
// The same variables with the same values once more, for the next round of a loop.
ScopeCell* copyScope(Heap& heap, ScopeCell* scope);

// ------------------------------------------------------- iterators, exceptions

// State of for-of, for-in, spreading and array patterns.
struct Iterator : Cell {
    enum class Form : std::uint8_t { Elements, Characters, Keys };

    Iterator(Form what, Value from) : Cell(CellKind::Iterator), form(what), source(from) {}

    Form form;
    Value source;
    std::uint32_t position = 0;
    bool done = false;
    std::vector<Value> keys;  // numbers for indexes, otherwise strings

    std::size_t charged() const { return keys.capacity() * sizeof(Value); }
    void trace(Marker& marker) const;
};

// The active calls at the time of an error, innermost first.
struct Trace {
    struct Call {
        const FunctionInfo* function;
        Position at;
    };
    // If there are more calls than this the middle is left out.
    static constexpr std::size_t kShown = 20;

    std::vector<Call> calls;
    std::size_t omitted = 0;  // calls missing after the first kShown / 2

    std::size_t charged() const { return calls.capacity() * sizeof(Call); }
};

struct ErrorObject : Object {
    explicit ErrorObject(Object* above) : Object(CellKind::Error, above) {}

    Trace trace;
};

// A value on its way from `throw` to `catch`.
struct Thrown : Cell {
    explicit Thrown(Value what) : Cell(CellKind::Thrown), value(what) {}

    Value value;
    Trace trace;  // only if the value is no error object, which has its own
};

}  // namespace jsteps
