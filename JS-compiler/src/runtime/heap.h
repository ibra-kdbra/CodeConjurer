#pragma once

#include "runtime/value.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <string_view>
#include <utility>
#include <vector>

namespace jsteps {

enum class CellKind : std::uint8_t {
    Free,  // unused place in a block of the heap
    String,
    Scope,
    Iterator,
    Thrown,
    // Objects of the language, all derived from Object.
    Plain,
    Array,
    Arguments,
    Error,
    Wrapper,  // new Number(1) and the like
    Native,
    Closure,
    Bound,
};

// The beginning of everything that is released automatically.
struct Cell {
    explicit Cell(CellKind k) : kind(k) {}
    Cell(const Cell&) = delete;
    Cell& operator=(const Cell&) = delete;

    CellKind kind;
    bool marked = false;
    bool atom = false;       // strings: the one copy that is used as a key
    bool frozen = false;     // objects: nothing can be changed
    std::uint32_t size = 0;  // bytes, set by the heap
};

class Heap;

// Collects what can be reached. Works with a list instead of recursion, so the
// depth of a structure does not matter.
class Marker {
public:
    void mark(Value value) {
        if (value.isCell()) {
            mark(value.cell());
        }
    }
    void mark(Cell* cell) {
        if (cell != nullptr && !cell->marked) {
            cell->marked = true;
            waiting_.push_back(cell);
        }
    }

private:
    friend class Heap;
    std::vector<Cell*> waiting_;
};

// Whoever holds references to cells outside of cells tells them here.
class RootSource {
public:
    virtual ~RootSource() = default;
    virtual void markRoots(Marker& marker) = 0;
};

// Memory of a running script. Cells that cannot be reached any more are released
// by collect(), which the engines call at places where every reference is known:
// at the start of a function and at the end of each round of a loop.
class Heap {
public:
    explicit Heap(std::size_t limit);
    ~Heap();
    Heap(const Heap&) = delete;
    Heap& operator=(const Heap&) = delete;

    // Makes a cell of type T with `extra` bytes behind it.
    template <class T, class... Args>
    T* make(std::size_t extra, Args&&... args) {
        const std::size_t size = sizeof(T) + extra;
        void* place = allocate(size);
        T* cell = new (place) T(std::forward<Args>(args)...);
        cell->size = static_cast<std::uint32_t>(size);
        if (keeping_) {
            kept_.push_back(Value::internal(cell));
        }
        return cell;
    }

    // The one string with this text that is used as a key.
    String* atom(std::u16string_view text);
    String* atom(String* text);
    String* atom(std::string_view ascii);

    // Counts memory that a cell holds outside of itself. Throws LimitReached.
    void charge(std::size_t bytes) {
        bytes_ += bytes;
        if (bytes_ > limit_) {
            exhausted();
        }
    }
    void discharge(std::size_t bytes) { bytes_ -= bytes; }
    // Throws LimitReached if there is no room for so many more bytes.
    void check(std::size_t bytes) {
        if (bytes > limit_ || bytes_ > limit_ - bytes) {
            exhausted();
        }
    }

    bool due() const { return bytes_ >= threshold_; }
    void collect(RootSource& roots);
    // Keeps a value until the end of the current KeepScope, if there is one.
    void keep(Value value) {
        if (keeping_ && value.isCell()) {
            kept_.push_back(value);
        }
    }
    // Makes due() true all the time, to find references that nobody knows of.
    void collectAlways() { always_ = true; threshold_ = 0; }

    std::size_t bytes() const { return bytes_; }
    std::size_t limit() const { return limit_; }
    std::size_t collections() const { return collections_; }

private:
    friend class KeepScope;
    struct Pool;

    void* allocate(std::size_t size);
    void release(Cell* cell);
    void trace(Cell* cell, Marker& marker);
    void sweep();
    void setThreshold();
    [[noreturn]] void exhausted();
    String** findAtom(std::u16string_view text, std::uint32_t hash);
    String* addAtom(String** place, String* text);
    void growAtoms();
    void sweepAtoms();

    std::unique_ptr<Pool> pool_;
    std::vector<Cell*> large_;
    std::size_t bytes_ = 0;
    std::size_t limit_;
    std::size_t threshold_;
    std::size_t collections_ = 0;
    bool always_ = false;
    // While this is set every new cell is remembered in kept_, see KeepScope.
    bool keeping_ = false;
    std::vector<Value> kept_;
    // Hash table of the atoms, its size is a power of two.
    std::vector<String*> atoms_;
    std::size_t atomCount_ = 0;
};

// Functions of the library and operators work with cells that only a C++
// variable knows. As long as such a scope exists, every new cell is kept until
// its end; cells that come from elsewhere are added with Heap::keep() if script
// code runs while they are in use.
class KeepScope {
public:
    explicit KeepScope(Heap& heap, bool keeping = true)
        : heap_(heap), size_(heap.kept_.size()), outer_(std::exchange(heap.keeping_, keeping)) {}
    ~KeepScope() {
        heap_.kept_.resize(size_);
        heap_.keeping_ = outer_;
    }
    KeepScope(const KeepScope&) = delete;
    KeepScope& operator=(const KeepScope&) = delete;

private:
    Heap& heap_;
    std::size_t size_;
    bool outer_;
};

}  // namespace jsteps
