// The command line: what was asked for, checked completely before anything happens.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace filelock::app {

enum class Command { Encrypt, Decrypt, Send, Receive, Info, Help, Version };

struct Options {
    Command command = Command::Help;
    std::string input; // "-" for standard input
    std::optional<std::string> output;

    bool legacy = false;
    bool force = false;
    bool quiet = false;
    std::optional<std::string> passwordFile;
    std::optional<int> passwordFd;

    std::uint8_t kdfCost = 17;
    std::uint64_t maxKdfMemoryMiB = 256;
    std::optional<std::uint64_t> maxSize;

    std::string host;       // send
    std::uint16_t port = 0; // send, receive
    std::string directory = ".";
    std::optional<std::string> bindAddress;
    std::optional<unsigned> waitSeconds;
    unsigned timeoutSeconds = 60;
};

/// `arguments` without the program name. Throws Failure(Reason::Usage) with an explanation.
Options parseOptions(const std::vector<std::string>& arguments);

std::string helpText();
std::string versionText();

} // namespace filelock::app
