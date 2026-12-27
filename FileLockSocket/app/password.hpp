// Getting the password: from the terminal without echo, from a file, or from an open descriptor.
#pragma once

#include "console.hpp"
#include "signals.hpp"

#include "filelock/bytes.hpp"

#include <optional>
#include <string>

namespace filelock::app {

inline constexpr std::size_t kMaxPassword = 1024;

struct PasswordRequest {
    std::optional<std::string> file;
    std::optional<int> descriptor;
    std::string prompt = "Password: ";
    bool confirm = false;    // ask twice; only on the terminal
    bool allowEmpty = false; // for the old format only
};

/// The first line without its end ("\n" or "\r\n"), every other byte as it is.
SecretBytes readPassword(const PasswordRequest& request, const SignalGate& gate, Console& console);

} // namespace filelock::app
