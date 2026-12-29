// The three built-in scenes. All places come from the seed, all content from formulas.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "lanthorn/scene.h"

namespace lanthorn {

const std::vector<std::string>& builtin_kinds();  // "rooms", "boxes", "crowd"

constexpr int kMostObjects = 1000000;

// `count` is the number of plants, boxes or figures; below 0 takes the usual one. Objects that found no place are reported.
Scene make_builtin(const std::string& kind, int count = -1, std::uint32_t seed = 1, const Report& report = {});

}  // namespace lanthorn
