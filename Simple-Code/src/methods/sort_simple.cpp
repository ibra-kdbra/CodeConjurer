// Bubble sort, selection sort and insertion sort: short, and slow for long lists.
//
// All three take time O(n^2) and need no memory besides the list. They differ in what
// they are good at, which the counters show (algo sort --stats):
//   bubble     swaps neighbours in the wrong order until there are none. One pass is enough
//              for a sorted list. Behind the last swap of a pass everything is in place.
//   selection  looks for the smallest remaining value and puts it in its place. It always
//              needs n (n-1) / 2 comparisons, but never more than n - 1 swaps.
//   insertion  takes the next value and pushes the larger ones before it one place back.
//              Fast if each value is already near its place; O(n) for a sorted list.
#include "methods/sorting.hpp"

#include <utility>

namespace algo {

void bubbleSort(List& list, Order& order, const Steps& steps) {
    std::size_t unsorted = list.size();
    for (int pass = 1; unsorted > 1; ++pass) {
        std::size_t lastSwap = 0;
        for (std::size_t i = 1; i < unsorted; ++i) {
            if (!order.before(list[i], list[i - 1])) continue;
            std::swap(list[i], list[i - 1]);
            order.moved(3);
            lastSwap = i;
        }
        unsorted = lastSwap;
        if (steps) steps("pass " + std::to_string(pass) + ": " + joinText(list));
    }
}

void selectionSort(List& list, Order& order, const Steps& steps) {
    for (std::size_t i = 0; i + 1 < list.size(); ++i) {
        std::size_t first = i;
        for (std::size_t j = i + 1; j < list.size(); ++j)
            if (order.before(list[j], list[first])) first = j;
        if (first != i) {
            std::swap(list[i], list[first]);
            order.moved(3);
        }
        if (steps) steps("pass " + std::to_string(i + 1) + ": " + joinText(list));
    }
}

void insertionSort(List& list, Order& order, const Steps& steps) {
    for (std::size_t i = 1; i < list.size(); ++i) {
        const std::int64_t value = list[i];
        std::size_t place = i;
        while (place > 0 && order.before(value, list[place - 1])) {
            list[place] = list[place - 1];
            order.moved();
            --place;
        }
        if (place != i) {
            list[place] = value;
            order.moved(2); // out of the list and back into it
        }
        if (steps) steps("pass " + std::to_string(i) + ": " + joinText(list));
    }
}

} // namespace algo
