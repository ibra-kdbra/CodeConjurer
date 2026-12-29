// Maximum of a sliding window.
//
// Idea: a value can never be a maximum again once a value that is at least as large
// has entered the window behind it. So only positions whose values get smaller from
// the front to the back have to wait. The maximum is always at the front.
//   - a new value first removes all smaller or equal values from the back,
//   - the front is removed when it leaves the window.
//
// Time O(n), because each position enters and leaves once; memory O(width).
#include "methods/lists.hpp"

#include <deque>

namespace algo {

List windowMaxima(const List& list, std::size_t width, const Steps& steps) {
    List maxima;
    std::deque<std::size_t> waiting;
    for (std::size_t i = 0; i < list.size(); ++i) {
        while (!waiting.empty() && list[waiting.back()] <= list[i]) waiting.pop_back();
        waiting.push_back(i);
        if (waiting.front() + width <= i) waiting.pop_front();
        if (i + 1 >= width) maxima.push_back(list[waiting.front()]);
        if (steps) {
            List values;
            for (const std::size_t position : waiting) values.push_back(list[position]);
            steps("after " + std::to_string(list[i]) + ": waiting " + joinText(values));
        }
    }
    return maxima;
}

} // namespace algo
