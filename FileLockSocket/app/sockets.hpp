// Host names, addresses and TCP. What happens on a connection is the library's business.
#pragma once

#include "signals.hpp"

#include "filelock/channel.hpp"
#include "filelock/files.hpp"

#include <cstdint>
#include <optional>
#include <string>

struct addrinfo;

namespace filelock::app {

struct Connection {
    UniqueFd socket;
    std::string peer; // address and port, for messages
};

/// Tries the addresses of the list in turn, each for at most `timeout`, and takes the first that answers.
Connection connectToAny(const addrinfo* addresses, Milliseconds timeout, const Interrupt& interrupt);

/// The same for all addresses of a host.
Connection connectTo(const std::string& host, std::uint16_t port, Milliseconds timeout, const SignalGate& gate);

class Listener {
public:
    /// `address` is numeric. Without one, listens on all IPv4 and IPv6 addresses.
    static Listener open(const std::optional<std::string>& address, std::uint16_t port);

    /// The address and port really in use.
    std::string localAddress() const;

    /// Waits for a connection. Throws Reason::TimedOut when `until` has passed.
    Connection accept(const std::optional<Clock::time_point>& until, const Interrupt& interrupt) const;

private:
    explicit Listener(UniqueFd socket) : socket_(std::move(socket)) {}
    UniqueFd socket_;
};

} // namespace filelock::app
