// A singly linked list.
//
// Each node knows only the next one. So adding at the front takes O(1), and adding or removing
// somewhere else means walking there from the front. The list also knows its last node, which
// makes adding at the end O(1), too.
//
// The nodes lie in one array and `next` is a place in it. This is the same idea as pointers,
// but the list can be copied, and no memory can be lost.
#pragma once

#include <utility>
#include <vector>

namespace algo {

template <typename T>
class LinkedList {
public:
    static constexpr int kNone = -1;

    int size() const { return size_; }
    int first() const { return first_; }
    int next(int node) const { return at(node).next; }
    const T& value(int node) const { return at(node).value; }

    void addFront(T value) {
        first_ = create(std::move(value), first_);
        if (last_ == kNone) last_ = first_;
    }
    void addBack(T value) {
        const int added = create(std::move(value), kNone);
        (last_ == kNone ? first_ : at(last_).next) = added;
        last_ = added;
    }
    void addAfter(int node, T value) {
        const int added = create(std::move(value), at(node).next);
        at(node).next = added;
        if (last_ == node) last_ = added;
    }
    // `before` is the node in front of the one that goes, kNone for the first node.
    void removeAfter(int before) {
        int& link = before == kNone ? first_ : at(before).next;
        const int doomed = link;
        link = at(doomed).next;
        if (last_ == doomed) last_ = before;
        unused_.push_back(doomed);
        --size_;
    }
    // Goes through the list once and turns every link around.
    void reverse() {
        int before = kNone;
        last_ = first_;
        for (int node = first_; node != kNone;) {
            const int next = std::exchange(at(node).next, before);
            before = node;
            node = next;
        }
        first_ = before;
    }
    std::vector<T> values() const {
        std::vector<T> result;
        for (int node = first_; node != kNone; node = next(node)) result.push_back(value(node));
        return result;
    }

private:
    struct Node {
        T value;
        int next;
    };
    Node& at(int node) { return nodes_[static_cast<std::size_t>(node)]; }
    const Node& at(int node) const { return nodes_[static_cast<std::size_t>(node)]; }
    int create(T value, int next) {
        ++size_;
        if (unused_.empty()) {
            nodes_.push_back({std::move(value), next});
            return static_cast<int>(nodes_.size()) - 1;
        }
        const int place = unused_.back();
        unused_.pop_back();
        at(place) = {std::move(value), next};
        return place;
    }

    std::vector<Node> nodes_;
    std::vector<int> unused_;
    int first_ = kNone;
    int last_ = kNone;
    int size_ = 0;
};

} // namespace algo
