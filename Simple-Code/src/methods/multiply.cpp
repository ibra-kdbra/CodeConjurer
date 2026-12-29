// Multiplication with additions only.
//
// Adding b to itself a times is hopeless for large numbers. The way out is to go
// through the decimal digits of one factor from the left, as in reading a number:
//     product = product * 10 + digit * b
// Both parts need additions only: 10 * p is (2p) + (8p) with 2p = p + p, 4p = 2p + 2p,
// 8p = 4p + 4p, and digit * b is b added up to nine times.
//
// This is the recursion  a * b = (a / 10) * b * 10 + (a % 10) * b  read from the inside,
// so its depth would be the number of digits, and the loop needs no depth at all.
//
// Time O(digits(a) * digits(b)), memory O(digits(a) + digits(b)).
#include "methods/amounts.hpp"

namespace algo {

Big multiplyByAddition(const Big& a, const Big& b, const Steps& steps) {
    const Big amountA = a.isNegative() ? -a : a;
    const Big amountB = b.isNegative() ? -b : b;
    // Fewer digits to go through means fewer rounds.
    const bool swap = amountA < amountB;
    const Big& added = swap ? amountB : amountA;
    const std::string digits = (swap ? amountA : amountB).toString();

    Big product;
    for (const char digit : digits) {
        Big twice = product + product;
        product = twice + twice;
        product += product;
        product += twice;
        for (char count = '0'; count < digit; ++count) product += added;
        if (steps) steps(std::string("digit ") + digit + ": " + product.toString());
    }
    return a.isNegative() != b.isNegative() ? -product : product;
}

} // namespace algo
