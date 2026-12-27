#include "runtime/object.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace jsteps {

namespace {

constexpr std::uint32_t kSmallTable = 8;  // tables up to this size have no hash table
constexpr std::uint32_t kEmpty = 0xFFFFFFFF;

void* allocateBytes(std::size_t bytes) {
    void* memory = std::malloc(bytes);
    if (memory == nullptr) {
        throw std::bad_alloc();
    }
    return memory;
}

}  // namespace

// ------------------------------------------------------------ PropertyTable

std::size_t PropertyTable::bytesFor(std::uint32_t capacity) {
    const std::size_t list = std::size_t{capacity} * sizeof(NamedValue);
    return capacity <= kSmallTable ? list : list + std::size_t{capacity} * 2 * sizeof(std::uint32_t);
}

NamedValue* PropertyTable::findHashed(const String* atom) const {
    const std::uint32_t mask = capacity_ * 2 - 1;
    for (std::uint32_t at = atom->hash & mask;; at = (at + 1) & mask) {
        const std::uint32_t place = buckets_[at];
        if (place == kEmpty) {
            return nullptr;
        }
        if (list_[place].has(atom)) {
            return &list_[place];
        }
    }
}

void PropertyTable::enter(std::uint32_t place) {
    const std::uint32_t mask = capacity_ * 2 - 1;
    std::uint32_t at = list_[place].key()->hash & mask;
    while (buckets_[at] != kEmpty) {
        at = (at + 1) & mask;
    }
    buckets_[at] = place;
}

// Moves the list to new memory without the deleted places.
void PropertyTable::rebuild(Heap& heap, std::uint32_t capacity) {
    heap.charge(bytesFor(capacity));
    auto* list = static_cast<NamedValue*>(allocateBytes(bytesFor(capacity)));
    std::uint32_t count = 0;
    for (std::uint32_t i = 0; i < used_; ++i) {
        if (list_[i].key() != nullptr) {
            new (&list[count++]) NamedValue(list_[i]);
        }
    }
    std::free(list_);
    heap.discharge(bytesFor(capacity_));
    list_ = list;
    used_ = count;
    capacity_ = capacity;
    buckets_ = nullptr;
    if (capacity > kSmallTable) {
        buckets_ = reinterpret_cast<std::uint32_t*>(list_ + capacity);
        std::fill(buckets_, buckets_ + std::size_t{capacity} * 2, kEmpty);
        for (std::uint32_t i = 0; i < used_; ++i) {
            enter(i);
        }
    }
}

void PropertyTable::add(Heap& heap, String* atom, Value value, unsigned limits) {
    if (used_ == capacity_) {
        std::uint32_t capacity = capacity_ == 0 ? 4 : capacity_;
        // With many deleted places the present size is enough.
        while (capacity < count_ + count_ / 2 + 1) {
            capacity *= 2;
        }
        rebuild(heap, capacity);
    }
    new (&list_[used_]) NamedValue{reinterpret_cast<std::uintptr_t>(atom) | limits, value};
    if (buckets_ != nullptr) {
        enter(used_);
    }
    ++used_;
    ++count_;
}

void PropertyTable::remove(Heap& heap, NamedValue* property) {
    // The place stays in the hash table, where nothing matches it any more.
    property->keyAndLimits = 0;
    property->value = Value();
    --count_;
    if (buckets_ == nullptr) {
        while (used_ > 0 && list_[used_ - 1].key() == nullptr) {
            --used_;
        }
    } else if (count_ * 4 < used_) {
        std::uint32_t capacity = kSmallTable;
        while (capacity < count_ * 2) {
            capacity *= 2;
        }
        rebuild(heap, capacity);
    }
}

void PropertyTable::trace(Marker& marker) const {
    for (std::uint32_t i = 0; i < used_; ++i) {
        marker.mark(list_[i].key());
        marker.mark(list_[i].value);
    }
}

void PropertyTable::clear(Heap& heap) {
    std::free(list_);
    heap.discharge(bytesFor(capacity_));
    list_ = nullptr;
    buckets_ = nullptr;
    used_ = count_ = capacity_ = 0;
}

// ----------------------------------------------------------------- Elements

Value Elements::getSparse(std::uint32_t index) const {
    const auto found = sparse_->find(index);
    return found == sparse_->end() ? Value::hole() : found->second;
}

void Elements::reserve(Heap& heap, std::uint32_t capacity) {
    if (capacity <= capacity_ || sparse_ != nullptr) {
        return;
    }
    heap.charge(std::size_t{capacity} * sizeof(Value));
    auto* memory = static_cast<Value*>(allocateBytes(std::size_t{capacity} * sizeof(Value)));
    if (count_ > 0) {
        std::memcpy(static_cast<void*>(memory), dense_, count_ * sizeof(Value));
    }
    if (dense_ != nullptr) {
        std::free(dense_ - skipped_);
    }
    heap.discharge((std::size_t{capacity_} + skipped_) * sizeof(Value));
    dense_ = memory;
    capacity_ = capacity;
    skipped_ = 0;
}

void Elements::set(Heap& heap, std::uint32_t index, Value value) {
    if (index < count_) {
        dense_[index] = value;
        return;
    }
    if (sparse_ != nullptr) {
        setSparse(heap, index, value);
        return;
    }
    if (index >= capacity_) {
        // The block is about to be copied, so there is time to count what is in
        // it: holes in front of `index` must not make it look well filled.
        if (index >= kSmallBlock && index / kPlacesPerNode > count()) {
            toSparse(heap);
            setSparse(heap, index, value);
            return;
        }
        const std::uint64_t wanted = std::max<std::uint64_t>(std::uint64_t{index} + 1, std::uint64_t{capacity_} * 3 / 2 + 4);
        reserve(heap, static_cast<std::uint32_t>(std::min<std::uint64_t>(wanted, kNone)));
    }
    while (count_ < index) {
        new (&dense_[count_++]) Value(Value::hole());
    }
    new (&dense_[count_++]) Value(value);
}

void Elements::toSparse(Heap& heap) {
    auto map = std::make_unique<Map>();
    for (std::uint32_t i = 0; i < count_; ++i) {
        if (!dense_[i].isHole()) {
            heap.charge(kNodeBytes);
            map->emplace_hint(map->end(), i, dense_[i]);
        }
    }
    if (dense_ != nullptr) {
        std::free(dense_ - skipped_);
    }
    heap.discharge((std::size_t{capacity_} + skipped_) * sizeof(Value));
    dense_ = nullptr;
    count_ = capacity_ = skipped_ = 0;
    sparse_ = map.release();
}

void Elements::setSparse(Heap& heap, std::uint32_t index, Value value) {
    const auto [place, added] = sparse_->insert_or_assign(index, value);
    (void)place;
    if (!added) {
        return;
    }
    heap.charge(kNodeBytes);
    // An array that is filled from its end becomes dense in the course of time.
    const std::size_t size = sparse_->size();
    if ((size & (size - 1)) == 0 && size >= 16 && sparse_->rbegin()->first / 2 < size) {
        const std::unique_ptr<Map> map(sparse_);
        sparse_ = nullptr;
        reserve(heap, map->rbegin()->first + 1);
        for (const auto& [key, element] : *map) {
            while (count_ < key) {
                new (&dense_[count_++]) Value(Value::hole());
            }
            new (&dense_[count_++]) Value(element);
        }
        heap.discharge(size * kNodeBytes);
    }
}

void Elements::remove(Heap& heap, std::uint32_t index) {
    if (index < count_) {
        dense_[index] = Value::hole();
        while (count_ > 0 && dense_[count_ - 1].isHole()) {
            --count_;
        }
        shrink(heap);
    } else if (sparse_ != nullptr && sparse_->erase(index) != 0) {
        heap.discharge(kNodeBytes);
    }
}

std::uint32_t Elements::next(std::uint32_t from) const {
    if (sparse_ != nullptr) {
        const auto found = sparse_->lower_bound(from);
        return found == sparse_->end() ? kNone : found->first;
    }
    while (from < count_ && dense_[from].isHole()) {
        ++from;
    }
    return from < count_ ? from : kNone;
}

std::uint32_t Elements::previous(std::uint32_t from) const {
    if (sparse_ != nullptr) {
        const auto found = sparse_->upper_bound(from);
        return found == sparse_->begin() ? kNone : std::prev(found)->first;
    }
    if (count_ == 0) {
        return kNone;
    }
    for (std::uint32_t at = std::min(from, count_ - 1) + 1; at-- > 0;) {
        if (!dense_[at].isHole()) {
            return at;
        }
    }
    return kNone;
}

void Elements::truncate(Heap& heap, std::uint32_t length) {
    count_ = std::min(count_, length);
    if (sparse_ != nullptr) {
        const auto first = sparse_->lower_bound(length);
        const std::size_t before = sparse_->size();
        sparse_->erase(first, sparse_->end());
        heap.discharge((before - sparse_->size()) * kNodeBytes);
    } else if (length == 0) {
        clear(heap);
    } else {
        shrink(heap);
    }
}

// Gives memory back when less than a quarter of the block is used. The new block
// has room for twice as many values as there are, so this happens so rarely that
// removing values one by one stays cheap.
void Elements::shrink(Heap& heap) {
    const std::size_t places = std::size_t{capacity_} + skipped_;
    if (places <= kSmallBlock || count_ >= places / 4) {
        return;
    }
    if (count_ == 0) {
        clear(heap);
        return;
    }
    const std::uint32_t capacity = count_ * 2;
    auto* memory = static_cast<Value*>(std::malloc(std::size_t{capacity} * sizeof(Value)));
    if (memory == nullptr) {
        return;  // the old block is still good
    }
    std::memcpy(static_cast<void*>(memory), dense_, count_ * sizeof(Value));
    std::free(dense_ - skipped_);
    heap.discharge(places * sizeof(Value));
    heap.charge(std::size_t{capacity} * sizeof(Value));
    dense_ = memory;
    capacity_ = capacity;
    skipped_ = 0;
}

void Elements::move(Heap& heap, std::uint32_t from, std::int64_t distance) {
    if (sparse_ != nullptr) {
        // Take out what moves, delete what it falls on, and put it back.
        std::vector<std::pair<std::uint32_t, Value>> moving;
        for (auto at = sparse_->lower_bound(from); at != sparse_->end(); ++at) {
            moving.emplace_back(at->first, at->second);
        }
        const std::int64_t first = distance < 0 ? from + distance : from;
        truncate(heap, static_cast<std::uint32_t>(first));
        for (const auto& [index, value] : moving) {
            const std::int64_t target = index + distance;
            if (target < std::int64_t{kNone}) {
                set(heap, static_cast<std::uint32_t>(target), value);
            }
        }
        return;
    }
    if (from >= count_) {
        if (distance < 0) {
            truncate(heap, static_cast<std::uint32_t>(std::min<std::int64_t>(from + distance, count_)));
        }
        return;
    }
    if (distance < 0) {
        const auto by = static_cast<std::uint32_t>(-distance);
        if (from == by) {
            // Removing from the front: only the start moves.
            dense_ += by;
            skipped_ += by;
            capacity_ -= by;
        } else {
            std::memmove(static_cast<void*>(dense_ + from - by), dense_ + from, (count_ - from) * sizeof(Value));
        }
        count_ -= by;
        shrink(heap);
        return;
    }
    const auto by = static_cast<std::uint32_t>(distance);
    const std::uint64_t wanted = std::uint64_t{count_} + by;
    if (wanted >= kNone) {
        toSparse(heap);
        move(heap, from, distance);
        return;
    }
    if (from == 0 && by <= skipped_) {
        dense_ -= by;
        skipped_ -= by;
        capacity_ += by;
    } else {
        if (wanted > capacity_) {
            reserve(heap, static_cast<std::uint32_t>(std::min<std::uint64_t>(wanted + wanted / 2, kNone)));
        }
        std::memmove(static_cast<void*>(dense_ + from + by), dense_ + from, (count_ - from) * sizeof(Value));
    }
    for (std::uint32_t i = from; i < from + by; ++i) {
        new (&dense_[i]) Value(Value::hole());
    }
    count_ += by;
}

std::size_t Elements::count() const {
    if (sparse_ != nullptr) {
        return sparse_->size();
    }
    std::size_t result = 0;
    for (std::uint32_t i = 0; i < count_; ++i) {
        result += dense_[i].isHole() ? 0 : 1;
    }
    return result;
}

void Elements::trace(Marker& marker) const {
    for (std::uint32_t i = 0; i < count_; ++i) {
        marker.mark(dense_[i]);
    }
    if (sparse_ != nullptr) {
        for (const auto& [index, value] : *sparse_) {
            marker.mark(value);
        }
    }
}

void Elements::clear(Heap& heap) {
    if (dense_ != nullptr) {
        std::free(dense_ - skipped_);
    }
    heap.discharge((std::size_t{capacity_} + skipped_) * sizeof(Value));
    if (sparse_ != nullptr) {
        heap.discharge(sparse_->size() * kNodeBytes);
        delete sparse_;
    }
    dense_ = nullptr;
    sparse_ = nullptr;
    count_ = capacity_ = skipped_ = 0;
}

// -------------------------------------------------------------------- cells

void Object::trace(Marker& marker) const {
    marker.mark(prototype);
    named.trace(marker);
    elements.trace(marker);
}

void Object::clear(Heap& heap) {
    named.clear(heap);
    elements.clear(heap);
}

void NativeFunction::trace(Marker& marker) const {
    Object::trace(marker);
    marker.mark(name);
}

void Closure::trace(Marker& marker) const {
    Object::trace(marker);
    marker.mark(scope);
    marker.mark(self);
    marker.mark(name);
}

void BoundFunction::trace(Marker& marker) const {
    Object::trace(marker);
    marker.mark(target);
    marker.mark(self);
    marker.mark(name);
    for (const Value value : arguments) {
        marker.mark(value);
    }
}

void ScopeCell::trace(Marker& marker) {
    marker.mark(outer);
    for (std::uint32_t i = 0; i < count; ++i) {
        marker.mark(slots()[i]);
    }
}

ScopeCell* makeScope(Heap& heap, ScopeCell* outer, std::uint32_t count) {
    return heap.make<ScopeCell>(std::size_t{count} * sizeof(Value), outer, count);
}

ScopeCell* copyScope(Heap& heap, ScopeCell* scope) {
    ScopeCell* copy = makeScope(heap, scope->outer, scope->count);
    std::copy(scope->slots(), scope->slots() + scope->count, copy->slots());
    return copy;
}

void Iterator::trace(Marker& marker) const {
    marker.mark(source);
    for (const Value key : keys) {
        marker.mark(key);
    }
}

}  // namespace jsteps
