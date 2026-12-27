#include "runtime/heap.h"

#include "base/budget.h"
#include "base/fault.h"
#include "runtime/object.h"
#include "runtime/string.h"

#include <algorithm>
#include <cstdlib>

// With a sanitizer every cell gets memory of its own, so that a use after its
// release is noticed.
#if defined(__SANITIZE_ADDRESS__)
#define JSTEPS_SINGLE_CELLS 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define JSTEPS_SINGLE_CELLS 1
#endif
#endif

namespace jsteps {

namespace {

// Up to this size cells come from blocks, larger ones directly from the system.
#ifdef JSTEPS_SINGLE_CELLS
constexpr std::size_t kLargestPooled = 0;
#else
constexpr std::size_t kLargestPooled = 256;
#endif
constexpr std::size_t kStep = 16;
constexpr std::size_t kBlockSize = 64 * 1024;

struct FreeCell : Cell {
    FreeCell() : Cell(CellKind::Free) {}
    FreeCell* next = nullptr;
};

}  // namespace

// Blocks that hold cells of equal size.
struct Heap::Pool {
    struct Block {
        std::byte* memory;
        std::size_t cellSize;
    };
    std::vector<Block> blocks;
    FreeCell* free[kLargestPooled / kStep + 1] = {};

    ~Pool() {
        for (const Block& block : blocks) {
            ::operator delete(block.memory);
        }
    }

    void* take(std::size_t size) {
        const std::size_t index = (size + kStep - 1) / kStep;
        if (free[index] == nullptr) {
            addBlock(index);
        }
        FreeCell* cell = free[index];
        free[index] = cell->next;
        return cell;
    }

    void addBlock(std::size_t index) {
        blocks.reserve(blocks.size() + 1);
        auto* memory = static_cast<std::byte*>(::operator new(kBlockSize));
        blocks.push_back({memory, index * kStep});
        linkAll(blocks.back());
    }

    void linkAll(const Block& block) {
        FreeCell*& head = free[block.cellSize / kStep];
        for (std::size_t at = kBlockSize / block.cellSize; at-- > 0;) {
            auto* cell = new (block.memory + at * block.cellSize) FreeCell;
            cell->next = head;
            head = cell;
        }
    }
};

Heap::Heap(std::size_t limit) : pool_(std::make_unique<Pool>()), limit_(limit), atoms_(1024, nullptr) {
    setThreshold();
}

Heap::~Heap() {
    for (Cell* cell : large_) {
        release(cell);
        ::operator delete(cell);
    }
    for (const Pool::Block& block : pool_->blocks) {
        for (std::size_t at = 0; at + block.cellSize <= kBlockSize; at += block.cellSize) {
            auto* cell = reinterpret_cast<Cell*>(block.memory + at);
            if (cell->kind != CellKind::Free) {
                release(cell);
            }
        }
    }
}

void* Heap::allocate(std::size_t size) {
    charge(size);
    if (size <= kLargestPooled) {
        return pool_->take(size);
    }
    large_.reserve(large_.size() == large_.capacity() ? large_.size() * 2 + 16 : 0);
    void* memory = ::operator new(size);
    large_.push_back(static_cast<Cell*>(memory));
    return memory;
}

void Heap::exhausted() {
    throw LimitReached("the script needs more than " + sizeToText(limit_) + " of memory");
}

void Heap::setThreshold() {
    // Collect when the memory has doubled, but keep a distance from the limit.
    const std::size_t doubled = bytes_ + std::max<std::size_t>(bytes_, std::size_t{16} << 20);
    const std::size_t halfway = bytes_ + (limit_ > bytes_ ? (limit_ - bytes_) / 2 : 0);
    threshold_ = always_ ? 0 : std::min(doubled, halfway);
}

void Heap::collect(RootSource& roots) {
    ++collections_;
    Marker marker;
    for (const Value value : kept_) {
        marker.mark(value);
    }
    roots.markRoots(marker);
    while (!marker.waiting_.empty()) {
        Cell* cell = marker.waiting_.back();
        marker.waiting_.pop_back();
        trace(cell, marker);
    }
    sweepAtoms();
    sweep();
    setThreshold();
}

void Heap::trace(Cell* cell, Marker& marker) {
    switch (cell->kind) {
        case CellKind::Free: return;
        case CellKind::String: {
            const auto* text = static_cast<String*>(cell);
            marker.mark(text->left);
            marker.mark(text->right);
            return;
        }
        case CellKind::Scope: static_cast<ScopeCell*>(cell)->trace(marker); return;
        case CellKind::Iterator: static_cast<Iterator*>(cell)->trace(marker); return;
        case CellKind::Thrown: marker.mark(static_cast<Thrown*>(cell)->value); return;
        case CellKind::Native: static_cast<NativeFunction*>(cell)->trace(marker); return;
        case CellKind::Closure: static_cast<Closure*>(cell)->trace(marker); return;
        case CellKind::Bound: static_cast<BoundFunction*>(cell)->trace(marker); return;
        case CellKind::Wrapper:
            marker.mark(static_cast<Wrapper*>(cell)->primitive);
            static_cast<Object*>(cell)->trace(marker);
            return;
        case CellKind::Plain:
        case CellKind::Array:
        case CellKind::Arguments:
        case CellKind::Error: static_cast<Object*>(cell)->trace(marker); return;
    }
}

// Gives back what the cell holds, but not the cell itself.
void Heap::release(Cell* cell) {
    discharge(cell->size);
    switch (cell->kind) {
        case CellKind::Free: return;
        case CellKind::String: {
            auto* text = static_cast<String*>(cell);
            if (text->ownsUnits) {
                discharge(text->length * sizeof(char16_t));
            }
            text->~String();
            return;
        }
        case CellKind::Scope: return;
        case CellKind::Iterator: {
            auto* iterator = static_cast<Iterator*>(cell);
            discharge(iterator->charged());
            iterator->~Iterator();
            return;
        }
        case CellKind::Thrown: {
            auto* thrown = static_cast<Thrown*>(cell);
            discharge(thrown->trace.charged());
            thrown->~Thrown();
            return;
        }
        case CellKind::Bound: {
            auto* bound = static_cast<BoundFunction*>(cell);
            discharge(bound->charged());
            bound->clear(*this);
            bound->~BoundFunction();
            return;
        }
        case CellKind::Error: {
            auto* error = static_cast<ErrorObject*>(cell);
            discharge(error->trace.charged());
            error->clear(*this);
            error->~ErrorObject();
            return;
        }
        case CellKind::Plain:
        case CellKind::Array:
        case CellKind::Arguments:
        case CellKind::Wrapper:
        case CellKind::Native:
        case CellKind::Closure: static_cast<Object*>(cell)->clear(*this); return;
    }
}

void Heap::sweep() {
    std::size_t keptCells = 0;
    for (Cell* cell : large_) {
        if (cell->marked) {
            cell->marked = false;
            large_[keptCells++] = cell;
        } else {
            release(cell);
            ::operator delete(cell);
        }
    }
    large_.resize(keptCells);

    std::fill(std::begin(pool_->free), std::end(pool_->free), nullptr);
    std::size_t keptBlocks = 0;
    std::size_t emptyBlocks = 0;
    for (const Pool::Block& block : pool_->blocks) {
        FreeCell*& head = pool_->free[block.cellSize / kStep];
        FreeCell* const before = head;
        bool used = false;
        for (std::size_t count = kBlockSize / block.cellSize, i = 0; i < count; ++i) {
            void* place = block.memory + i * block.cellSize;
            auto* cell = static_cast<Cell*>(place);
            if (cell->marked) {
                cell->marked = false;
                used = true;
                continue;
            }
            if (cell->kind != CellKind::Free) {
                release(cell);
            }
            auto* free = new (place) FreeCell;
            free->next = head;
            head = free;
        }
        // Some empty blocks stay in stock, the others go back to the system.
        if (!used && ++emptyBlocks > 16 + keptBlocks / 4) {
            head = before;
            ::operator delete(block.memory);
        } else {
            pool_->blocks[keptBlocks++] = block;
        }
    }
    pool_->blocks.resize(keptBlocks);
}

// ------------------------------------------------------------------- atoms

String** Heap::findAtom(std::u16string_view text, std::uint32_t hash) {
    const std::size_t mask = atoms_.size() - 1;
    for (std::size_t at = hash & mask;; at = (at + 1) & mask) {
        String*& place = atoms_[at];
        if (place == nullptr ||
            (place->hash == hash && std::u16string_view(place->units, place->length) == text)) {
            return &place;
        }
    }
}

String* Heap::addAtom(String** place, String* text) {
    text->atom = true;
    *place = text;
    if (++atomCount_ * 2 > atoms_.size()) {
        growAtoms();
    }
    return text;
}

String* Heap::atom(std::u16string_view text) {
    const std::uint32_t hash = hashOf(text);
    String** place = findAtom(text, hash);
    if (*place != nullptr) {
        return *place;
    }
    String* made = makeString(*this, text);
    made->hash = hash;
    return addAtom(place, made);
}

String* Heap::atom(String* text) {
    if (text->atom) {
        return text;
    }
    const std::u16string_view units = text->view(*this);
    if (text->hash == 0) {
        text->hash = hashOf(units);
    }
    String** place = findAtom(units, text->hash);
    return *place != nullptr ? *place : addAtom(place, text);
}

String* Heap::atom(std::string_view ascii) { return atom(std::u16string(ascii.begin(), ascii.end())); }

void Heap::growAtoms() {
    std::vector<String*> old(atoms_.size() * 2, nullptr);
    old.swap(atoms_);
    const std::size_t mask = atoms_.size() - 1;
    for (String* text : old) {
        if (text != nullptr) {
            std::size_t at = text->hash & mask;
            while (atoms_[at] != nullptr) {
                at = (at + 1) & mask;
            }
            atoms_[at] = text;
        }
    }
}

// Atoms that nobody else refers to are about to be released.
void Heap::sweepAtoms() {
    std::vector<String*> alive;
    for (String*& text : atoms_) {
        if (text != nullptr && text->marked) {
            alive.push_back(text);
        }
        text = nullptr;
    }
    atomCount_ = alive.size();
    if (atoms_.size() > 1024 && atomCount_ * 8 < atoms_.size()) {
        std::size_t size = 1024;
        while (size < atomCount_ * 4) {
            size *= 2;
        }
        atoms_.assign(size, nullptr);
    }
    const std::size_t mask = atoms_.size() - 1;
    for (String* text : alive) {
        std::size_t at = text->hash & mask;
        while (atoms_[at] != nullptr) {
            at = (at + 1) & mask;
        }
        atoms_[at] = text;
    }
}

}  // namespace jsteps
