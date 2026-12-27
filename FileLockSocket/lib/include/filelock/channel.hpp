// One connected socket with deadlines. The rest of the library never calls send or recv.
#pragma once

#include "filelock/files.hpp"
#include "filelock/stream.hpp"

#include <chrono>
#include <string>

namespace filelock {

using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::milliseconds;

class Channel {
public:
    /// Takes any connected stream socket and makes it non-blocking.
    Channel(UniqueFd socket, Interrupt interrupt = {});

    /// Reads until `into` is full, the other side has finished (short count), or the deadline has passed.
    std::size_t receive(MutableBytes into, Clock::time_point deadline, const std::string& waitingFor);

    enum class Sent { All, PeerSpoke };
    /// Sends all of `data`, but gives up as soon as the other side says something or closes: in this protocol
    /// nobody interrupts a sender except to refuse.
    Sent sendUnlessAnswered(ByteView data, Clock::time_point deadline);
    /// Sends all of `data` whatever the other side does.
    void send(ByteView data, Clock::time_point deadline);

    /// Tells the other side that nothing more will come. Receiving stays possible.
    void finishSending();

    /// Reads and drops what still arrives, until the other side closes or the deadline passes. Closing a socket
    /// with unread data makes the system reset the connection, and the reset can overtake our last message.
    void discardInput(Clock::time_point deadline) noexcept;

    /// From now on a stop request no longer interrupts reading and writing. For the short goodbye only.
    void ignoreInterrupt() { interrupt_ = Interrupt(); }
    void heedInterrupt(const Interrupt& interrupt) { interrupt_ = interrupt; }
    const Interrupt& interrupt() const { return interrupt_; }

private:
    short wait(short events, Clock::time_point deadline, const std::string& waitingFor);

    UniqueFd socket_;
    Interrupt interrupt_;
};

} // namespace filelock
