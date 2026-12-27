#include "sockets.hpp"

#include "filelock/failure.hpp"
#include "filelock/names.hpp"

#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <memory>

namespace filelock::app {
namespace {

struct AddressListDeleter {
    void operator()(addrinfo* list) const { ::freeaddrinfo(list); }
};
using AddressList = std::unique_ptr<addrinfo, AddressListDeleter>;

/// `failureReason`: whether a name that cannot be resolved is the user's or the network's fault.
AddressList resolve(const char* host, std::uint16_t port, int flags, Reason failureReason)
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = flags | AI_NUMERICSERV;
    addrinfo* list = nullptr;
    const int error = ::getaddrinfo(host, std::to_string(port).c_str(), &hints, &list);
    if (error != 0)
        throw Failure(failureReason, "cannot use the address \"" + printable(host == nullptr ? "" : host) + "\": " +
                                         (error == EAI_SYSTEM ? errorText(errno) : ::gai_strerror(error)));
    return AddressList(list);
}

std::string describeAddress(const sockaddr* address, socklen_t length)
{
    char host[NI_MAXHOST];
    char port[NI_MAXSERV];
    if (::getnameinfo(address, length, host, sizeof host, port, sizeof port, NI_NUMERICHOST | NI_NUMERICSERV) != 0)
        return "an unknown address";
    std::string text = host;
    const std::string mapped = "::ffff:"; // an IPv4 peer on a socket for both families
    if (text.compare(0, mapped.size(), mapped) == 0 && text.find('.') != std::string::npos)
        text.erase(0, mapped.size());
    if (text.find(':') != std::string::npos)
        text = "[" + text + "]";
    return text + ":" + port;
}

void setOption(int fd, int level, int name, int value)
{
    // All of these only tune the connection; it works without them.
    ::setsockopt(fd, level, name, &value, sizeof value);
}

void tuneConnection(int fd)
{
    setOption(fd, IPPROTO_TCP, TCP_NODELAY, 1);
    // Keep little unsent data in the system's buffer, so that "everything is sent" is nearly true when the wait for
    // the receiver's answer begins, also on a slow line.
    setOption(fd, IPPROTO_TCP, TCP_NOTSENT_LOWAT, 128 * 1024);
}

/// Returns 0 or a value of errno.
int finishConnecting(int fd, Clock::time_point deadline, const Interrupt& interrupt)
{
    for (;;) {
        const auto left = std::max<long long>(std::chrono::ceil<Milliseconds>(deadline - Clock::now()).count(), 0);
        pollfd entries[2] = {{fd, POLLOUT, 0}, {interrupt.fd(), POLLIN, 0}};
        const int ready = ::poll(entries, 2, static_cast<int>(std::min<long long>(left, 60'000)));
        if (ready < 0 && errno != EINTR)
            return errno;
        if (ready == 0 && left == 0)
            return ETIMEDOUT;
        if (ready <= 0)
            continue;
        if (entries[1].revents != 0)
            interrupt.check();
        if (entries[0].revents == 0)
            continue;
        int error = 0;
        socklen_t length = sizeof error;
        return ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) == 0 ? error : errno;
    }
}

} // namespace

Connection connectToAny(const addrinfo* addresses, Milliseconds timeout, const Interrupt& interrupt)
{
    std::string problem;
    for (const addrinfo* a = addresses; a != nullptr; a = a->ai_next) {
        const std::string name = describeAddress(a->ai_addr, a->ai_addrlen);
        UniqueFd fd(::socket(a->ai_family, a->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, a->ai_protocol));
        int error = fd ? 0 : errno;
        if (fd && ::connect(fd.get(), a->ai_addr, a->ai_addrlen) != 0)
            error = errno == EINPROGRESS || errno == EINTR
                        ? finishConnecting(fd.get(), Clock::now() + timeout, interrupt)
                        : errno;
        if (error == 0) {
            tuneConnection(fd.get());
            return {std::move(fd), name};
        }
        problem += (problem.empty() ? "" : "; ") + name + ": " + errorText(error);
    }
    throw Failure(Reason::Network, "cannot connect to " + problem);
}

Connection connectTo(const std::string& host, std::uint16_t port, Milliseconds timeout, const SignalGate& gate)
{
    AddressList addresses;
    {
        const SignalGate::Open open(gate); // the resolver cannot be interrupted otherwise
        addresses = resolve(host.c_str(), port, 0, Reason::Network);
    }
    return connectToAny(addresses.get(), timeout, gate.interrupt());
}

Listener Listener::open(const std::optional<std::string>& address, std::uint16_t port)
{
    const AddressList addresses =
        address ? resolve(address->c_str(), port, AI_PASSIVE | AI_NUMERICHOST, Reason::Usage)
                : resolve(nullptr, port, AI_PASSIVE, Reason::System);
    // Without an address, one IPv6 socket can serve both families; if there is no IPv6, take the IPv4 entry.
    int error = 0;
    for (const int family : {AF_INET6, AF_INET}) {
        for (const addrinfo* a = addresses.get(); a != nullptr; a = a->ai_next) {
            if (a->ai_family != family)
                continue;
            UniqueFd fd(::socket(a->ai_family, a->ai_socktype | SOCK_NONBLOCK | SOCK_CLOEXEC, a->ai_protocol));
            if (!fd) {
                error = errno;
                continue;
            }
            setOption(fd.get(), SOL_SOCKET, SO_REUSEADDR, 1);
            if (family == AF_INET6)
                setOption(fd.get(), IPPROTO_IPV6, IPV6_V6ONLY, address ? 1 : 0);
            if (::bind(fd.get(), a->ai_addr, a->ai_addrlen) == 0 && ::listen(fd.get(), 16) == 0)
                return Listener(std::move(fd));
            error = errno;
            if (error == EADDRINUSE) // the port is taken; the other family alone would be a surprise
                throwSystem("cannot listen on port " + std::to_string(port), error);
        }
    }
    throwSystem("cannot listen on port " + std::to_string(port), error);
}

std::string Listener::localAddress() const
{
    sockaddr_storage address{};
    socklen_t length = sizeof address;
    if (::getsockname(socket_.get(), reinterpret_cast<sockaddr*>(&address), &length) != 0)
        throwSystem("cannot examine the listening socket", errno);
    return describeAddress(reinterpret_cast<const sockaddr*>(&address), length);
}

Connection Listener::accept(const std::optional<Clock::time_point>& until, const Interrupt& interrupt) const
{
    for (;;) {
        int timeout = -1;
        if (until) {
            const auto left = std::chrono::ceil<Milliseconds>(*until - Clock::now()).count();
            if (left <= 0)
                throw Failure(Reason::TimedOut, "no file was received in the given time");
            timeout = static_cast<int>(std::min<long long>(left, 60'000));
        }
        pollfd entries[2] = {{socket_.get(), POLLIN, 0}, {interrupt.fd(), POLLIN, 0}};
        const int ready = ::poll(entries, 2, timeout);
        if (ready < 0 && errno != EINTR)
            throwSystem("cannot wait for a connection", errno);
        interrupt.check();
        if (ready <= 0)
            continue;
        sockaddr_storage address{};
        socklen_t length = sizeof address;
        UniqueFd fd(::accept4(socket_.get(), reinterpret_cast<sockaddr*>(&address), &length, SOCK_CLOEXEC));
        if (fd) {
            tuneConnection(fd.get());
            return {std::move(fd), describeAddress(reinterpret_cast<const sockaddr*>(&address), length)};
        }
        // Everything else belongs to a connection that was gone before we got to it.
        if (errno == EMFILE || errno == ENFILE || errno == ENOBUFS || errno == ENOMEM || errno == EBADF)
            throwSystem("cannot accept a connection", errno);
    }
}

} // namespace filelock::app
