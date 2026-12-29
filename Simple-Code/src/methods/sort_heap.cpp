// Heap sort.
//
// Idea: a heap is a binary tree in an array: the children of place i are at 2i + 1 and
// 2i + 2, and no parent is smaller than its children. So the largest value is at the front.
// Swap it with the last place, make the heap one shorter, and let the new front value sink
// to its place again.
//
// Building the heap from the bottom takes O(n), the n removals O(log n) each.
// Time O(n log n) for every list, memory O(1). Equal elements do not keep their order.
#include "methods/sorting.hpp"

#include <utility>

namespace algo {
namespace {

void sink(List& list, std::size_t place, std::size_t size, Order& order) {
    const std::int64_t value = list[place];
    const std::size_t start = place;
    for (std::size_t child = 2 * place + 1; child < size; child = 2 * place + 1) {
        if (child + 1 < size && order.before(list[child], list[child + 1])) ++child;
        if (!order.before(value, list[child])) break;
        list[place] = list[child];
        order.moved();
        place = child;
    }
    if (place != start) {
        list[place] = value;
        order.moved(2); // out of the list and back into it
    }
}

} // namespace

void heapSort(List& list, Order& order, const Steps& steps) {
    for (std::size_t i = list.size() / 2; i-- > 0;) sink(list, i, list.size(), order);
    if (steps && list.size() > 1) steps("heap: " + joinText(list));
    for (std::size_t size = list.size(); size > 1; --size) {
        std::swap(list[0], list[size - 1]);
        order.moved(3);
        sink(list, 0, size - 1, order);
        if (steps) steps("pass " + std::to_string(list.size() - size + 1) + ": " + joinText(list));
    }
}

} // namespace algo
