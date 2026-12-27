#include "sockets.hpp"
#include "support.hpp"

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/eventfd.h>
#include <sys/socket.h>

namespace filelock::test {
namespace {

using namespace std::chrono_literals;

/// A list as the resolver would deliver it.
class Addresses {
public:
    Addresses(std::initializer_list<const char*> hosts, std::uint16_t port) : sockets_(hosts.size()), entries_(hosts.size())
    {
        std::size_t i = 0;
        for (const char* host : hosts) {
            sockets_[i].sin_family = AF_INET;
            sockets_[i].sin_port = htons(port);
            ::inet_pton(AF_INET, host, &sockets_[i].sin_addr);
            entries_[i].ai_family = AF_INET;
            entries_[i].ai_socktype = SOCK_STREAM;
            entries_[i].ai_addr = reinterpret_cast<sockaddr*>(&sockets_[i]);
            entries_[i].ai_addrlen = sizeof(sockaddr_in);
            entries_[i].ai_next = i + 1 < entries_.size() ? &entries_[i + 1] : nullptr;
            ++i;
        }
    }
    const addrinfo* list() const { return entries_.data(); }

private:
    std::vector<sockaddr_in> sockets_;
    std::vector<addrinfo> entries_;
};

std::uint16_t portOf(const app::Listener& listener)
{
    const std::string address = listener.localAddress();
    return static_cast<std::uint16_t>(std::stoi(address.substr(address.rfind(':') + 1)));
}

TEST(Connect, TakesTheFirstAddressThatAnswers)
{
    const app::Listener listener = app::Listener::open("127.0.0.1", 0);
    const std::uint16_t port = portOf(listener);
    const app::Connection connection = app::connectToAny(Addresses({"127.0.0.2", "127.0.0.3", "127.0.0.1"}, port).list(),
                                                         10s, Interrupt());
    EXPECT_TRUE(connection.socket);
    EXPECT_EQ(connection.peer, "127.0.0.1:" + std::to_string(port));
}

TEST(Connect, NamesEveryAddressThatFailed)
{
    std::uint16_t port = 0;
    {
        port = portOf(app::Listener::open("127.0.0.1", 0));
    }
    std::string message;
    EXPECT_EQ(reasonOf([&] { app::connectToAny(Addresses({"127.0.0.1", "127.0.0.2"}, port).list(), 10s, Interrupt()); },
                       &message),
              Reason::Network);
    EXPECT_NE(message.find("127.0.0.1:"), std::string::npos) << message;
    EXPECT_NE(message.find("127.0.0.2:"), std::string::npos) << message;
}

/// A listener whose queue is full: further connections get no answer at all, as from a filtered address.
struct SilentHost {
    SilentHost()
    {
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t length = sizeof address;
        auto* const generic = reinterpret_cast<sockaddr*>(&address);
        if (::bind(listener.get(), generic, length) != 0 || ::listen(listener.get(), 0) != 0 ||
            ::getsockname(listener.get(), generic, &length) != 0)
            throw std::runtime_error("listener");
        for (UniqueFd& fd : waiting) {
            fd = UniqueFd(::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
            ::connect(fd.get(), generic, length);
        }
    }
    std::uint16_t port() const { return ntohs(address.sin_port); }

    UniqueFd listener{::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)};
    sockaddr_in address{};
    UniqueFd waiting[4];
};

TEST(Connect, GivesUpOnASilentHost)
{
    const SilentHost host;
    std::string message;
    EXPECT_EQ(reasonOf([&] { app::connectToAny(Addresses({"127.0.0.1"}, host.port()).list(), 100ms, Interrupt()); },
                       &message),
              Reason::Network);
    EXPECT_NE(message.find("timed out"), std::string::npos) << message;
}

TEST(Connect, StopRequestEndsTheWait)
{
    const SilentHost host;
    const UniqueFd event(::eventfd(1, EFD_CLOEXEC));
    EXPECT_EQ(reasonOf([&] {
                  app::connectToAny(Addresses({"127.0.0.1"}, host.port()).list(), 60s, Interrupt(event.get()));
              }),
              Reason::Interrupted);
}

} // namespace
} // namespace filelock::test
