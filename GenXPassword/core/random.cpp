#include "random.h"

#include <algorithm>

#if defined(_WIN32)
#include <windows.h>
#include <bcrypt.h>
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) \
    || defined(__DragonFly__) || defined(__ANDROID__)
#include <stdlib.h>
#elif defined(__linux__)
#include <cerrno>
#include <cstring>
#include <string>
#include <sys/random.h>
#else
#error "GenXPassword knows no cryptographic random generator for this platform"
#endif

namespace genx {

void SystemRandom::fill(unsigned char *out, std::size_t size)
{
#if defined(_WIN32)
    while (size != 0) {
        const ULONG chunk{ static_cast<ULONG>(std::min<std::size_t>(size, 1U << 20)) };
        if (BCryptGenRandom(nullptr, out, chunk, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
            throw RandomError{ "the Windows random generator failed (BCryptGenRandom)" };
        out += chunk;
        size -= chunk;
    }
#elif defined(__linux__) && !defined(__ANDROID__)
    // Flags 0: wait until the kernel generator has been seeded once, then never block again.
    while (size != 0) {
        const ssize_t got{ getrandom(out, size, 0) };
        if (got > 0) {
            out += got;
            size -= static_cast<std::size_t>(got);
        } else if (got == 0 || errno != EINTR) {
            throw RandomError{ std::string{ "the system random generator failed (getrandom): " }
                               + (got == 0? "no data": std::strerror(errno)) };
        }
    }
#else
    // Cannot fail by contract.
    arc4random_buf(out, size);
#endif
}

namespace {

unsigned bitsToCover(std::uint32_t bound)
{
    unsigned bits{ 0 };
    for (std::uint32_t top{ bound - 1 }; top != 0; top >>= 1)
        ++bits;
    return bits;
}

// Each try is accepted with a probability of at least 1/2, so a working source gets here once in 2^256 calls.
constexpr int MAX_TRIES{ 256 };

[[noreturn]] void brokenSource()
{
    throw RandomError{ "the random generator keeps returning unusable values" };
}

} // namespace

UniformSampler::~UniformSampler()
{
    secureWipe(buffer.data(), buffer.size());
}

unsigned char UniformSampler::nextByte()
{
    if (position == buffer.size()) {
        source.fill(buffer.data(), buffer.size());
        position = 0;
    }
    const unsigned char byte{ buffer[position] };
    buffer[position++] = 0;
    return byte;
}

std::uint32_t UniformSampler::nextBits(unsigned bits)
{
    std::uint32_t value{ 0 };
    for (unsigned got{ 0 }; got < bits; got += 8)
        value = (value << 8) | nextByte();
    return bits >= 32? value: value & ((std::uint32_t{ 1 } << bits) - 1);
}

std::uint32_t UniformSampler::below(std::uint32_t bound)
{
    if (bound == 0)
        throw std::invalid_argument{ "UniformSampler::below: empty range" };
    const unsigned bits{ bitsToCover(bound) };
    for (int tries{ 0 }; tries < MAX_TRIES; ++tries) {
        const std::uint32_t value{ nextBits(bits) };
        if (value < bound)
            return value;
    }
    brokenSource();
}

BigUInt UniformSampler::below(const BigUInt &bound)
{
    if (bound.isZero())
        throw std::invalid_argument{ "UniformSampler::below: empty range" };
    const std::size_t bits{ bound.bitLength() };
    for (int tries{ 0 }; tries < MAX_TRIES; ++tries) {
        SecretVector<std::uint32_t> limbs;
        limbs.reserve(bits / 32 + 1);
        for (std::size_t left{ bits }; left != 0;) {
            const unsigned take{ static_cast<unsigned>(std::min<std::size_t>(left, 32)) };
            limbs.push_back(nextBits(take));
            left -= take;
        }
        BigUInt value{ BigUInt::fromLimbs(std::move(limbs)) };
        if (value < bound)
            return value;
    }
    brokenSource();
}

} // namespace genx
