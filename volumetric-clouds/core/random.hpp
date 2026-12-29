// Random numbers that belong to a place: the same everywhere, in every order, on every computer. The shaders calculate the
// same function.
#pragma once

#include <cstdint>

namespace nimbus {

// Mixes all bits; different numbers give different results.
constexpr std::uint32_t scramble(std::uint32_t v) {
    v ^= v >> 16;
    v *= 0x9E3779B1U;
    v ^= v >> 15;
    v *= 0x85EBCA77U;
    v ^= v >> 13;
    v *= 0xC2B2AE3DU;
    return v ^ v >> 16;
}
constexpr std::uint32_t scramble(std::uint32_t a, std::uint32_t b) { return scramble(a ^ (scramble(b) + 0x7F4A7C15U)); }
constexpr std::uint32_t scramble(std::uint32_t a, std::uint32_t b, std::uint32_t c) { return scramble(scramble(a, b), c); }
constexpr std::uint32_t scramble(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) { return scramble(scramble(a, b, c), d); }

// From 0 up to, but not including, 1; a multiple of 2^-24, so that a float holds it exactly.
constexpr double fractionOf(std::uint32_t v) { return (v >> 8) / 16777216.0; }

}  // namespace nimbus
