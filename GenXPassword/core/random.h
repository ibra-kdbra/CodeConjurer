#ifndef GENX_RANDOM_H
#define GENX_RANDOM_H

#include "biguint.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace genx {

// No usable randomness. Never recovered from by falling back to something weaker.
class RandomError: public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// Where random bytes come from. Tests plug in a reproducible source here.
class RandomSource
{
public:
    virtual ~RandomSource() = default;
    // Fills the whole buffer or throws RandomError.
    virtual void fill(unsigned char *out, std::size_t size) = 0;
};

// The operating system's cryptographic generator:
// getrandom() on Linux, arc4random_buf() on macOS, the BSDs and Android, BCryptGenRandom() on Windows.
class SystemRandom final: public RandomSource
{
public:
    void fill(unsigned char *out, std::size_t size) override;
};

// Uniform choices. The generators only see this interface, so a test can walk through every
// possible outcome and add up exact probabilities.
class UniformSource
{
public:
    virtual ~UniformSource() = default;
    // Uniform in [0, bound). bound must not be 0.
    virtual std::uint32_t below(std::uint32_t bound) = 0;
    virtual BigUInt below(const BigUInt &bound) = 0;
};

// Turns random bytes into uniform choices without modulo bias: draw just enough bits to cover
// the bound and draw again when the value falls outside. "random % bound" would favour the low values
// whenever bound does not divide the range of the random number.
class UniformSampler final: public UniformSource
{
public:
    explicit UniformSampler(RandomSource &source): source{ source } { }
    ~UniformSampler() override;
    UniformSampler(const UniformSampler &) = delete;
    UniformSampler &operator=(const UniformSampler &) = delete;

    std::uint32_t below(std::uint32_t bound) override;
    BigUInt below(const BigUInt &bound) override;

private:
    unsigned char nextByte();
    std::uint32_t nextBits(unsigned bits);

    RandomSource &source;
    // One system call per 64 bytes. Bytes are erased as they are used.
    std::array<unsigned char, 64> buffer{};
    std::size_t position{ buffer.size() };
};

} // namespace genx

#endif
