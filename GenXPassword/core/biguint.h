#ifndef GENX_BIGUINT_H
#define GENX_BIGUINT_H

#include "secret.h"

#include <cstdint>
#include <string>

namespace genx {

// Unsigned integer of any size, with just the operations needed to count passwords exactly.
// The numbers are far beyond double: 512 characters out of 94 make about 10^1010 passwords.
class BigUInt
{
public:
    BigUInt(std::uint64_t value = 0);
    static BigUInt fromLimbs(SecretVector<std::uint32_t> littleEndianLimbs);

    // *this += value * factor
    void addProduct(const BigUInt &value, std::uint32_t factor);
    // *this -= other; other must not be larger than *this
    void subtract(const BigUInt &other);

    int compare(const BigUInt &other) const noexcept;
    bool isZero() const noexcept { return limbs.empty(); }
    std::size_t bitLength() const noexcept;
    double log2() const;
    std::string toDecimal() const;

    friend bool operator<(const BigUInt &a, const BigUInt &b) noexcept { return a.compare(b) < 0; }
    friend bool operator==(const BigUInt &a, const BigUInt &b) noexcept { return a.compare(b) == 0; }

private:
    void trim();

    // Least significant limb first, no zero limbs at the top. Wiped, because random draws are kept in here too.
    SecretVector<std::uint32_t> limbs;
};

} // namespace genx

#endif
