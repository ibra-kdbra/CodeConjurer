// The game as a program for pipes: commands in, lines with the state out.
#pragma once

#include "game.h"

#include <iosfwd>
#include <string>
#include <vector>

namespace pong {

constexpr double kLongestRun = 3600; // seconds of one command
constexpr std::size_t kLongestScript = 1024 * 1024; // bytes

struct Command {
    enum class Kind { Run, Serve, Right, Left, Pause, State };
    Kind kind = Kind::State;
    double value = 0;
};

struct Script {
    std::vector<Command> commands;
    std::vector<std::string> faults; // each begins with the number of the line
};

Script parseScript(const std::string& text);

// Stops early if `out` fails.
void runScript(const std::vector<Command>& commands, const GameSettings& settings, std::ostream& out);

// The line that the command `state` writes, without the line break.
std::string describe(const Game& game);

// Plays the text of a file and returns the exit status. `name` stands in the messages.
int simulate(const std::string& text, const std::string& name, const GameSettings& settings, std::ostream& out,
             std::ostream& errors);

} // namespace pong
