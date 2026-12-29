// Seven ways to sort a list.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/steps.hpp"
#include "methods/lists.hpp"

namespace algo {

// Says which of two values comes first, and counts how often it was asked and how often
// a value was moved. This makes the methods comparable.
class Order {
public:
    explicit Order(bool descending = false) : descending_(descending) {}

    bool before(std::int64_t a, std::int64_t b) {
        ++comparisons_;
        return descending_ ? b < a : a < b;
    }
    void moved(std::uint64_t count = 1) { moves_ += count; }

    bool descending() const { return descending_; }
    std::uint64_t comparisons() const { return comparisons_; }
    std::uint64_t moves() const { return moves_; }

private:
    bool descending_;
    std::uint64_t comparisons_ = 0;
    std::uint64_t moves_ = 0; // writing a value into the list or into other memory; a swap is 3
};

void bubbleSort(List& list, Order& order, const Steps& steps = {});
void selectionSort(List& list, Order& order, const Steps& steps = {});
void insertionSort(List& list, Order& order, const Steps& steps = {});
void mergeSort(List& list, Order& order, const Steps& steps = {});
void quickSort(List& list, Order& order, const Steps& steps = {});
void heapSort(List& list, Order& order, const Steps& steps = {});
// Needs a counter for each number between the smallest and the largest value; throws
// LimitError if these do not fit into memory bytes.
void countingSort(List& list, Order& order, std::uint64_t memory, const Steps& steps = {});

} // namespace algo
