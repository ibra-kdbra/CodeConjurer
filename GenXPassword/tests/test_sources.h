#ifndef GENX_TEST_SOURCES_H
#define GENX_TEST_SOURCES_H

#include "random.h"

#include <algorithm>
#include <cstdint>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// Reproducible bytes. The output of std::mt19937_64 is fixed by the C++ standard.
class SeededSource final: public genx::RandomSource
{
public:
    explicit SeededSource(std::uint64_t seed): engine{ seed } { }
    void fill(unsigned char *out, std::size_t size) override
    {
        for (std::size_t i{ 0 }; i < size; ++i)
            out[i] = static_cast<unsigned char>(engine() >> 56);
    }

private:
    std::mt19937_64 engine;
};

// The same few bytes again and again.
class RepeatingSource final: public genx::RandomSource
{
public:
    explicit RepeatingSource(std::vector<unsigned char> pattern): pattern{ std::move(pattern) } { }
    void fill(unsigned char *out, std::size_t size) override
    {
        for (std::size_t i{ 0 }; i < size; ++i)
            out[i] = pattern[next++ % pattern.size()];
    }

private:
    std::vector<unsigned char> pattern;
    std::size_t next{ 0 };
};

class FailingSource final: public genx::RandomSource
{
public:
    void fill(unsigned char *, std::size_t) override { throw genx::RandomError{ "no randomness today" }; }
};

// Walks through every sequence of choices a generator can make:
//   AllChoices all; do { use(all); weight 1 / all.denominator(); } while (all.advance());
class AllChoices final: public genx::UniformSource
{
public:
    std::uint32_t below(std::uint32_t bound) override { return static_cast<std::uint32_t>(choose(bound)); }
    genx::BigUInt below(const genx::BigUInt &bound) override { return choose(std::stoull(bound.toDecimal())); }

    // Product of the number of alternatives at every step: this sequence has the probability 1 / denominator().
    std::uint64_t denominator() const
    {
        std::uint64_t product{ 1 };
        for (const Step &step: path)
            product *= step.bound;
        return product;
    }

    // Moves on to the next sequence, false after the last one.
    bool advance()
    {
        position = 0;
        while (!path.empty() && ++path.back().value == path.back().bound)
            path.pop_back();
        return !path.empty();
    }

private:
    struct Step { std::uint64_t value, bound; };

    std::uint64_t choose(std::uint64_t bound)
    {
        if (bound == 0)
            throw std::logic_error{ "a choice between nothing" };
        if (position == path.size())
            path.push_back({ 0, bound });
        return path[position++].value;
    }

    std::vector<Step> path;
    std::size_t position{ 0 };
};

// Pearson's statistic for "all counts are equally likely".
inline double chiSquare(const std::vector<std::uint64_t> &counts)
{
    const double expected{ static_cast<double>(std::accumulate(counts.begin(), counts.end(), std::uint64_t{ 0 }))
                           / static_cast<double>(counts.size()) };
    double sum{ 0.0 };
    for (const std::uint64_t count: counts)
        sum += (static_cast<double>(count) - expected) * (static_cast<double>(count) - expected) / expected;
    return sum;
}

#endif
