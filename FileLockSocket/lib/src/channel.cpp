#include "filelock/channel.hpp"

#include "filelock/failure.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>

#include <algorithm>
#include <cerrno>

namespace filelock {
namespace {

bool wouldBlock(int error) { return error == EAGAIN || error == EWOULDBLOCK || error == EINTR; }

[[noreturn]] void throwBroken(int error)
{
    throw Failure(Reason::Network, "the connection broke: " + errorText(error));
}

} // namespace

Channel::Channel(UniqueFd socket, Interrupt interrupt) : socket_(std::move(socket)), interrupt_(interrupt)
{
    const int flags = ::fcntl(socket_.get(), F_GETFL);
    if (flags < 0 || ::fcntl(socket_.get(), F_SETFL, flags | O_NONBLOCK) != 0)
        throwSystem("cannot prepare the connection", errno);
}

short Channel::wait(short events, Clock::time_point deadline, const std::string& waitingFor)
{
    for (;;) {
        // After the deadline, look once more without waiting: the delay may have been ours, if the program was
        // suspended for example, and then the data is here already.
        const auto left = std::max<long long>(std::chrono::ceil<Milliseconds>(deadline - Clock::now()).count(), 0);
        pollfd entries[2] = {{socket_.get(), events, 0}, {interrupt_.fd(), POLLIN, 0}};
        const int ready = ::poll(entries, 2, static_cast<int>(std::min<long long>(left, 60'000)));
        if (ready < 0 && errno != EINTR)
            throwSystem("cannot wait for the connection", errno);
        if (ready == 0 && left == 0)
            throw Failure(Reason::TimedOut, "timed out while " + waitingFor);
        if (ready <= 0)
            continue;
        if (entries[1].revents != 0)
            interrupt_.check();
        if (entries[0].revents != 0)
            return entries[0].revents;
    }
}

std::size_t Channel::receive(MutableBytes into, Clock::time_point deadline, const std::string& waitingFor)
{
    std::size_t filled = 0;
    while (filled < into.size) {
        wait(POLLIN, deadline, waitingFor);
        const ssize_t got = ::recv(socket_.get(), into.data + filled, into.size - filled, 0);
        if (got == 0)
            break;
        if (got > 0)
            filled += static_cast<std::size_t>(got);
        else if (!wouldBlock(errno))
            throwBroken(errno);
    }
    return filled;
}

Channel::Sent Channel::sendUnlessAnswered(ByteView data, Clock::time_point deadline)
{
    for (std::size_t done = 0; done < data.size;) {
        const short ready = wait(POLLIN | POLLOUT, deadline, "sending; the other side does not take the data");
        // Hang-ups and errors count as an answer, too: a refusal that arrived before them can still be read.
        if ((ready & ~POLLOUT) != 0)
            return Sent::PeerSpoke;
        const ssize_t sent = ::send(socket_.get(), data.data + done, data.size - done, MSG_NOSIGNAL);
        if (sent >= 0)
            done += static_cast<std::size_t>(sent);
        else if (!wouldBlock(errno))
            return Sent::PeerSpoke;
    }
    return Sent::All;
}

void Channel::send(ByteView data, Clock::time_point deadline)
{
    for (std::size_t done = 0; done < data.size;) {
        wait(POLLOUT, deadline, "answering");
        const ssize_t sent = ::send(socket_.get(), data.data + done, data.size - done, MSG_NOSIGNAL);
        if (sent >= 0)
            done += static_cast<std::size_t>(sent);
        else if (!wouldBlock(errno))
            throwBroken(errno);
    }
}

void Channel::finishSending()
{
    // Failing is possible only if the connection is gone, which the next read reports better.
    ::shutdown(socket_.get(), SHUT_WR);
}

void Channel::discardInput(Clock::time_point deadline) noexcept
{
    std::array<std::uint8_t, 4096> dropped;
    try {
        while (receive(dropped, deadline, "closing the connection") == dropped.size()) {
        }
    } catch (const std::exception&) {
        // Nothing depends on what would have come.
    }
}

} // namespace filelock
