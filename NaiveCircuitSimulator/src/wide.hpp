#pragma once

#include <cmath>

// Arithmetic with about 32 significant digits: a number is the unevaluated sum of two doubles (T. J. Dekker, "A
// floating-point technique for extending the available precision", 1971). Circuit equations need it. With 1 microohm
// next to 1 teraohm the conductances differ by a factor of 1e18, which is more than the 16 digits of a double hold.
//
// The algorithms rely on every operation being rounded exactly as written, so the files that use this header are
// compiled with -ffp-contract=off and must never see -ffast-math.
namespace nodewise::detail {

struct Wide {
    double hi = 0;
    double lo = 0;

    constexpr Wide() = default;
    constexpr Wide(double value) : hi(value) {}  // implicit on purpose, every double is a Wide
    constexpr Wide(double high, double low) : hi(high), lo(low) {}

    explicit operator double() const { return hi; }
};

// Rounding leaves something like 1e-32 where the exact result is 0. Whatever is that small beside the numbers it was
// made from is noise.
inline constexpr double noise_level = 0x1p-85;

// a + b exactly, for |a| >= |b| in the first and any order in the second function.
inline Wide sum_ordered(double a, double b) {
    const double sum = a + b;
    return {sum, b - (sum - a)};
}
inline Wide sum_exact(double a, double b) {
    const double sum = a + b;
    const double b_part = sum - a;
    return {sum, (a - (sum - b_part)) + (b - b_part)};
}

// a * b exactly, by halves of 26 bits.
inline Wide product_exact(double a, double b) {
    constexpr double splitter = 134217729.0;  // 2^27 + 1
    const double product = a * b;
    const double a_scaled = splitter * a;
    const double a_high = a_scaled - (a_scaled - a);
    const double a_low = a - a_high;
    const double b_scaled = splitter * b;
    const double b_high = b_scaled - (b_scaled - b);
    const double b_low = b - b_high;
    return {product, ((a_high * b_high - product) + a_high * b_low + a_low * b_high) + a_low * b_low};
}

inline Wide operator-(const Wide& a) { return {-a.hi, -a.lo}; }

inline Wide operator+(const Wide& a, const Wide& b) {
    const Wide high = sum_exact(a.hi, b.hi);
    const Wide low = sum_exact(a.lo, b.lo);
    const Wide partial = sum_ordered(high.hi, high.lo + low.hi);
    return sum_ordered(partial.hi, partial.lo + low.lo);
}
inline Wide operator-(const Wide& a, const Wide& b) { return a + -b; }

inline Wide operator*(const Wide& a, const Wide& b) {
    const Wide main = product_exact(a.hi, b.hi);
    return sum_ordered(main.hi, main.lo + (a.hi * b.lo + a.lo * b.hi));
}

inline Wide operator/(const Wide& a, const Wide& b) {
    const double first = a.hi / b.hi;
    Wide rest = a - b * Wide(first);
    const double second = rest.hi / b.hi;
    rest = rest - b * Wide(second);
    const double third = rest.hi / b.hi;
    return sum_ordered(first, second) + Wide(third);
}

inline Wide& operator+=(Wide& a, const Wide& b) { return a = a + b; }
inline Wide& operator-=(Wide& a, const Wide& b) { return a = a - b; }

inline double magnitude(const Wide& value) { return std::fabs(value.hi); }
inline bool is_zero(const Wide& value) { return value.hi == 0; }

struct WideComplex {
    Wide re;
    Wide im;

    constexpr WideComplex() = default;
    constexpr WideComplex(double value) : re(value) {}
    constexpr WideComplex(const Wide& real) : re(real) {}
    constexpr WideComplex(const Wide& real, const Wide& imaginary) : re(real), im(imaginary) {}
};

inline WideComplex operator-(const WideComplex& a) { return {-a.re, -a.im}; }
inline WideComplex operator+(const WideComplex& a, const WideComplex& b) { return {a.re + b.re, a.im + b.im}; }
inline WideComplex operator-(const WideComplex& a, const WideComplex& b) { return {a.re - b.re, a.im - b.im}; }
inline WideComplex operator*(const WideComplex& a, const WideComplex& b) {
    return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re};
}
inline WideComplex operator/(const WideComplex& a, const WideComplex& b) {
    // Divided by the larger part first (R. L. Smith, 1962), so that squares cannot overflow.
    if (magnitude(b.re) >= magnitude(b.im)) {
        const Wide ratio = b.im / b.re;
        const Wide scale = b.re + b.im * ratio;
        return {(a.re + a.im * ratio) / scale, (a.im - a.re * ratio) / scale};
    }
    const Wide ratio = b.re / b.im;
    const Wide scale = b.im + b.re * ratio;
    return {(a.re * ratio + a.im) / scale, (a.im * ratio - a.re) / scale};
}
inline WideComplex& operator+=(WideComplex& a, const WideComplex& b) { return a = a + b; }
inline WideComplex& operator-=(WideComplex& a, const WideComplex& b) { return a = a - b; }

inline double magnitude(const WideComplex& value) { return magnitude(value.re) + magnitude(value.im); }
inline bool is_zero(const WideComplex& value) { return is_zero(value.re) && is_zero(value.im); }

}  // namespace nodewise::detail
