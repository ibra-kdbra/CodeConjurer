// The command line.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace hangman {

enum class Task { Play, Check, ListInfo, Help, Version };

struct Options {
    Task task = Task::Play;
    std::string wordsPath;   // empty: the personal list or the built-in one
    std::string checkPath;
    std::string category;
    int maxErrors = 6;
    bool hideHint = false;
    int minLength = 1;
    int maxLength = 40;
    std::optional<std::uint64_t> seed;
    std::optional<double> autoNextSeconds;
    bool mute = false;
    bool save = true;
    bool strictAccents = false;
    bool repeatLostWords = true;
    bool terminal = false;
};

struct ParsedOptions {
    Options options;
    std::string error; // empty if the command line is right
};

// `arguments` without the name of the program.
ParsedOptions parseOptions(const std::vector<std::string>& arguments);

std::string helpText();

} // namespace hangman
