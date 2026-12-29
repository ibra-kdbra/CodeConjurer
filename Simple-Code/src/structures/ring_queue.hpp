// A queue in a ring of places.
//
// The elements lie in an array of fixed size. `front` is the place of the oldest one; the
// others follow, and after the last place comes the first one again. So nothing has to be
// moved when the oldest element leaves: only `front` goes on by one.
//
// The number of elements is stored, too. With two marks alone an empty queue and a full one
// would look the same.
//
// All operations take O(1).
#pragma once

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace algo {

template <typename T>
class RingQueue {
public:
    explicit RingQueue(std::size_t capacity, std::size_t front = 0) : places_(capacity), front_(front % capacity) {}

    std::size_t capacity() const { return places_.size(); }
    std::size_t size() const { return size_; }
    bool isFull() const { return size_ == places_.size(); }
    bool isEmpty() const { return size_ == 0; }

    std::size_t frontPlace() const { return front_; }
    // The place of the newest element; of an empty queue it is the front place.
    std::size_t rearPlace() const { return size_ == 0 ? front_ : place(size_ - 1); }
    // The element at a place, or nothing.
    const std::optional<T>& at(std::size_t place) const { return places_[place]; }

    // false if the queue is full.
    bool enqueue(T value) {
        if (isFull()) return false;
        places_[place(size_)] = std::move(value);
        ++size_;
        return true;
    }
    const std::optional<T>& front() const { return places_[front_]; }
    // Nothing if the queue is empty.
    std::optional<T> dequeue() {
        if (isEmpty()) return std::nullopt;
        std::optional<T> value = std::exchange(places_[front_], std::nullopt);
        front_ = place(1);
        --size_;
        return value;
    }
    // From the oldest to the newest.
    std::vector<T> values() const {
        std::vector<T> result;
        for (std::size_t i = 0; i < size_; ++i) result.push_back(*places_[place(i)]);
        return result;
    }

private:
    std::size_t place(std::size_t offset) const { return (front_ + offset) % places_.size(); }

    std::vector<std::optional<T>> places_;
    std::size_t front_;
    std::size_t size_ = 0;
};

} // namespace algo
