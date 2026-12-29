// A binary heap in an array.
//
// The children of place i are at 2i + 1 and 2i + 2. No element comes after one of its
// children, so the first element is the smallest or the largest one, depending on `before`.
//
//   insert   puts the element at the end and lets it rise while it comes before its parent.
//   extract  takes the first element, puts the last one in its place and lets it sink:
//            it changes places with the child that comes first, until it fits.
//
// Both take O(log n), because the tree has only log2(n) levels.
#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace algo {

template <typename T, typename Before = std::less<T>>
class Heap {
public:
    explicit Heap(Before before = {}) : before_(std::move(before)) {}
    // Arranges the elements from the last parent up to the root; this takes O(n) in total.
    Heap(std::vector<T> elements, Before before) : elements_(std::move(elements)), before_(std::move(before)) {
        for (std::size_t i = elements_.size() / 2; i-- > 0;) sink(i);
    }

    std::size_t size() const { return elements_.size(); }
    const std::vector<T>& elements() const { return elements_; }

    // `watch` is called for the new element at the end and after each exchange.
    void insert(T element, const std::function<void()>& watch = {}) {
        elements_.push_back(std::move(element));
        if (watch) watch();
        for (std::size_t place = elements_.size() - 1; place > 0;) {
            const std::size_t parent = (place - 1) / 2;
            if (!before_(elements_[place], elements_[parent])) break;
            std::swap(elements_[place], elements_[parent]);
            if (watch) watch();
            place = parent;
        }
    }
    // `watch` is called when the last element stands in front and after each exchange.
    std::optional<T> extract(const std::function<void()>& watch = {}) {
        if (elements_.empty()) return std::nullopt;
        std::swap(elements_.front(), elements_.back());
        std::optional<T> top = std::move(elements_.back());
        elements_.pop_back();
        if (watch) watch();
        sink(0, watch);
        return top;
    }

private:
    void sink(std::size_t place, const std::function<void()>& watch = {}) {
        for (;;) {
            std::size_t first = place;
            for (const std::size_t child : {2 * place + 1, 2 * place + 2})
                if (child < elements_.size() && before_(elements_[child], elements_[first])) first = child;
            if (first == place) return;
            std::swap(elements_[place], elements_[first]);
            if (watch) watch();
            place = first;
        }
    }

    std::vector<T> elements_;
    Before before_;
};

} // namespace algo
