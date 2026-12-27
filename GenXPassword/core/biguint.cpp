#include "biguint.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace genx {

BigUInt::BigUInt(std::uint64_t value)
{
    for (; value != 0; value >>= 32)
        limbs.push_back(static_cast<std::uint32_t>(value));
}

BigUInt BigUInt::fromLimbs(SecretVector<std::uint32_t> littleEndianLimbs)
{
    BigUInt result;
    result.limbs = std::move(littleEndianLimbs);
    result.trim();
    return result;
}

void BigUInt::addProduct(const BigUInt &value, std::uint32_t factor)
{
    if (factor == 0 || value.isZero())
        return;
    if (limbs.size() < value.limbs.size())
        limbs.resize(value.limbs.size());

    // Cannot overflow: (2^32-1)^2 + 2 * (2^32-1) == 2^64 - 1
    std::uint64_t carry{ 0 };
    for (std::size_t i{ 0 }; i < limbs.size(); ++i) {
        const std::uint64_t limb{ i < value.limbs.size()? value.limbs[i]: 0U };
        carry += limb * factor + limbs[i];
        limbs[i] = static_cast<std::uint32_t>(carry);
        carry >>= 32;
        if (carry == 0 && i >= value.limbs.size())
            return;
    }
    if (carry != 0)
        limbs.push_back(static_cast<std::uint32_t>(carry));
}

void BigUInt::subtract(const BigUInt &other)
{
    std::uint64_t borrow{ 0 };
    for (std::size_t i{ 0 }; i < limbs.size() && (borrow != 0 || i < other.limbs.size()); ++i) {
        const std::uint64_t take{ (i < other.limbs.size()? other.limbs[i]: 0U) + borrow };
        borrow = limbs[i] < take;
        limbs[i] = static_cast<std::uint32_t>(limbs[i] - take);
    }
    trim();
}

int BigUInt::compare(const BigUInt &other) const noexcept
{
    if (limbs.size() != other.limbs.size())
        return limbs.size() < other.limbs.size()? -1: 1;
    for (std::size_t i{ limbs.size() }; i-- > 0;)
        if (limbs[i] != other.limbs[i])
            return limbs[i] < other.limbs[i]? -1: 1;
    return 0;
}

std::size_t BigUInt::bitLength() const noexcept
{
    if (limbs.empty())
        return 0;
    std::size_t bits{ (limbs.size() - 1) * 32 };
    for (std::uint32_t top{ limbs.back() }; top != 0; top >>= 1)
        ++bits;
    return bits;
}

double BigUInt::log2() const
{
    // Three limbs hold at least 65 significant bits, more than a double can.
    const std::size_t used{ std::min<std::size_t>(limbs.size(), 3) };
    double top{ 0.0 };
    for (std::size_t i{ 0 }; i < used; ++i)
        top = top * 4294967296.0 + limbs[limbs.size() - 1 - i];
    return std::log2(top) + 32.0 * static_cast<double>(limbs.size() - used);
}

std::string BigUInt::toDecimal() const
{
    if (isZero())
        return "0";
    std::string digits;
    SecretVector<std::uint32_t> rest{ limbs };
    while (!rest.empty()) {
        std::uint64_t remainder{ 0 };
        for (std::size_t i{ rest.size() }; i-- > 0;) {
            remainder = (remainder << 32) | rest[i];
            rest[i] = static_cast<std::uint32_t>(remainder / 10);
            remainder %= 10;
        }
        digits.push_back(static_cast<char>('0' + remainder));
        while (!rest.empty() && rest.back() == 0)
            rest.pop_back();
    }
    std::reverse(digits.begin(), digits.end());
    return digits;
}

void BigUInt::trim()
{
    while (!limbs.empty() && limbs.back() == 0)
        limbs.pop_back();
}

} // namespace genx
