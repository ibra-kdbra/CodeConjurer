#pragma once

#include "rules.h"

#include <iosfwd>
#include <string>

namespace snake {

constexpr const char* simulation_keys = "udlr.";

/// Plays one step per character: u d l r turn before the step, a "." goes on. Ends early with the game.
Course simulate(const Field& field, std::uint64_t seed, const std::string& steps);

/// Prints the field ('@' head, 'o' body, '*' food) and the numbers of the game.
void print_course(const Course& course, std::ostream& output);

} // namespace snake
