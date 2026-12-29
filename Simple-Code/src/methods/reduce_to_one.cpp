// Fewest steps down to 1. An even number must be halved, an odd one may be changed
// by one in either direction.
//
// Idea: after an odd number n comes an even one, and it is halved next. So the only
// choice is between n - 1 and n + 1, and one of the two is a multiple of 4: it can be
// halved twice in a row. Going there is never worse. The exception is 3, where
// 3 -> 2 -> 1 is shorter than 3 -> 4 -> 2 -> 1.
//
// Why it is right: let f be the fewest steps. Neighbours differ by at most one,
// |f(m) - f(m+1)| <= 1, because one step leads from one to the other or, for odd m,
// their halves are neighbours or equal. If n = 4k + 1, the ways are 2 + f(2k) steps
// and 2 + f(2k+1) steps; f(2k) = 1 + f(k), and f(2k+1) = 1 + min(f(2k), f(2k+2)) =
// 2 + min(f(k), f(k+1)) >= 1 + f(k). So n - 1 is at least as good. n = 4k + 3 is the
// mirror image with k >= 1.
//
// Time O(digits^2), memory O(digits): about log2(n) halvings.
#include "methods/amounts.hpp"

namespace algo {

std::uint64_t stepsToOne(Big number, const Steps& steps) {
    const Big one(1);
    const Big three(3);
    std::uint64_t count = 0;
    if (steps) steps(number.toString());
    while (number != one) {
        if (!number.isOdd()) number.divideBy(2);
        else if (number == three || number.modulo4() == 1) number -= one;
        else number += one;
        ++count;
        if (steps) steps(number.toString());
    }
    return count;
}

} // namespace algo
