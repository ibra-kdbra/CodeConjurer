// The command line.
#pragma once

#include "game.h"

#include <optional>
#include <string>
#include <vector>

namespace pong {

constexpr int kMostPoints = 99;

enum class Task { Play, Simulate, ListControllers, Help, Version };

struct Options {
    Task task = Task::Play;
    GameSettings game;
    bool hasSeed = false; // false: the caller chooses one
    int controller = 0;
    std::string simulation; // file name, - is standard input
};

struct ParsedOptions {
    Options options;
    std::string error; // empty if everything is right
};

ParsedOptions parseOptions(const std::vector<std::string>& arguments);

std::string usage();

// A whole number without sign, blanks or anything else around it, from `low` to `high`.
std::optional<std::uint64_t> parseWhole(const std::string& text, std::uint64_t low, std::uint64_t high);

// The text without control characters, so that a message cannot disturb the terminal, and cut after `longest` bytes.
std::string printable(const std::string& text, std::size_t longest = 60);

} // namespace pong
