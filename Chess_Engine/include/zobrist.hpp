/*
This was made by ibra-kdbra 
https://github.com/ibra-kdbra
I'm trying to build this with all programming languages I konw.
*/

#pragma once

#include "utils.hpp"

#include <array>

namespace Chess
{
namespace Zobrist
{

struct Keys {
   std::array<std::array<Key, 64>, 12> psq{};
   std::array<Key, 8> enpassant{};
   std::array<Key, 16> castling_rights{};
   Key side_to_move{};
};

// The keys are the same at each run: searches have to be reproducible, and a
// bug depending on random keys would be impossible to track down.
constexpr Keys make_keys() {
   uint64_t state = 0x436F6E6A75726572ull;
   // splitmix64, by Sebastiano Vigna (public domain, https://prng.di.unimi.it/splitmix64.c)
   auto next = [&state]() constexpr -> Key {
      uint64_t z = (state += 0x9E3779B97F4A7C15ull);
      z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
      z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
      return z ^ (z >> 31);
   };
   Keys k{};
   for (auto& piece: k.psq) for (auto& n: piece) n = next();
   for (auto& n: k.enpassant) n = next();
   for (auto& n: k.castling_rights) n = next();
   k.side_to_move = next();
   return k;
}

inline constexpr Keys keys = make_keys();

} // namespace Zobrist
} // namespace Chess
