// All balanced sequences of brackets, in order, '(' before ')'.
//
// The recursive definition: at each place one may open a bracket if there are some
// left, and close one if more are open than closed. Trying '(' first gives the order.
//
// The same without recursion: start with the first sequence, ((...)), and step to the
// next one. The next sequence shares the longest possible beginning. So look from the
// end for the last '(' that can become ')': there must be a bracket open before it.
// Behind the changed place comes the smallest ending: all remaining '(' and then ')'.
//
// Time O(pairs) for each sequence, on average O(1); memory O(pairs).
//
// Their number is the Catalan number C(n), with C(0) = 1 and
//     C(n) = C(n-1) * 2 * (2n - 1) / (n + 1).
#include "methods/amounts.hpp"

namespace algo {

void balancedBrackets(std::size_t pairs, const std::function<bool(const std::string&)>& receiver) {
    std::string sequence(pairs, '(');
    sequence.append(pairs, ')');
    while (receiver(sequence)) {
        std::size_t open = 0;   // '(' behind the place, including the place itself
        std::size_t closed = 0; // ')' behind the place
        std::size_t place = sequence.size();
        while (place > 0) {
            --place;
            if (sequence[place] == ')') {
                ++closed;
                continue;
            }
            ++open;
            // Before the place, closed - open brackets are open.
            if (closed > open) break;
            if (place == 0) return;
        }
        if (sequence.empty()) return;
        sequence[place] = ')';
        std::size_t at = place + 1;
        for (std::size_t i = 0; i < open; ++i) sequence[at++] = '(';
        while (at < sequence.size()) sequence[at++] = ')';
    }
}

Big countBalancedBrackets(std::uint32_t pairs, const Steps& steps) {
    Big count(1);
    for (std::uint32_t n = 1; n <= pairs; ++n) {
        count.multiplyBy(2);
        count.multiplyBy(2 * n - 1);
        count.divideBy(n + 1);
        if (steps) steps("C(" + std::to_string(n) + ") = " + count.toString());
    }
    return count;
}

} // namespace algo
