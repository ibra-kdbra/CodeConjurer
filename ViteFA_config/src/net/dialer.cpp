#include "net/dialer.h"

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <mutex>
#include <system_error>
#include <thread>

namespace vitefa {
namespace {

std::vector<SocketAddress> ask(const Endpoint& endpoint, int flags, std::string& problem) {
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = flags | AI_NUMERICSERV;
  addrinfo* list = nullptr;
  const int status = ::getaddrinfo(endpoint.host.c_str(), std::to_string(endpoint.port).c_str(), &hints, &list);
  std::vector<SocketAddress> result;
  if (status != 0) {
    problem = "cannot find '" + endpoint.host + "': " + (status == EAI_SYSTEM ? error_text(errno) : ::gai_strerror(status));
    return result;
  }
  for (const addrinfo* entry = list; entry != nullptr; entry = entry->ai_next) {
    if (entry->ai_addrlen > sizeof(SocketAddress::bytes)) continue;
    SocketAddress& address = result.emplace_back();
    std::memcpy(address.bytes, entry->ai_addr, entry->ai_addrlen);
    address.length = entry->ai_addrlen;
    address.family = entry->ai_family;
  }
  ::freeaddrinfo(list);
  if (result.empty()) problem = "'" + endpoint.host + "' has no address";
  return result;
}

}  // namespace

std::string address_text(const SocketAddress& address) {
  char host[INET6_ADDRSTRLEN] = {};
  if (address.family == AF_INET) {
    sockaddr_in in{};
    std::memcpy(&in, address.bytes, sizeof in);
    ::inet_ntop(AF_INET, &in.sin_addr, host, sizeof host);
    return Endpoint{host, ntohs(in.sin_port)}.text();
  }
  if (address.family == AF_INET6) {
    sockaddr_in6 in{};
    std::memcpy(&in, address.bytes, sizeof in);
    ::inet_ntop(AF_INET6, &in.sin6_addr, host, sizeof host);
    return Endpoint{host, ntohs(in.sin6_port)}.text();
  }
  return "unknown";
}

std::vector<SocketAddress> resolve(const Endpoint& endpoint, bool passive) {
  std::string problem;
  auto result = ask(endpoint, passive ? AI_PASSIVE : 0, problem);
  if (result.empty()) throw Error(Status::unreachable, problem);
  return result;
}

struct Lookup::Shared {
  std::mutex mutex;
  Fd event;  // closed when both the thread and the owner are done with it
  std::vector<SocketAddress> addresses;
  std::string problem;
  bool done = false;
};

Lookup::Lookup(Loop& loop, const Endpoint& endpoint, Result result) : loop_(loop), shared_(std::make_shared<Shared>()) {
  shared_->event = Fd(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
  if (!shared_->event) throw Error(Status::refused, "cannot create an event: " + error_text(errno));
  loop_.watch(shared_->event.get(), EPOLLIN, [this, result = std::move(result)](std::uint32_t) {
    const std::shared_ptr<Shared> shared = shared_;
    {
      const std::lock_guard<std::mutex> guard(shared->mutex);
      if (!shared->done) return;
    }
    loop_.forget(shared->event.get());
    result(std::move(shared->addresses), shared->problem);
  });
  const auto work = [shared = shared_, endpoint](int flags) {
    std::string problem;
    auto addresses = ask(endpoint, flags, problem);
    const bool found = !addresses.empty();
    if (!found && flags != 0) return false;
    const std::lock_guard<std::mutex> guard(shared->mutex);
    shared->addresses = std::move(addresses);
    shared->problem = std::move(problem);
    shared->done = true;
    const std::uint64_t one = 1;
    [[maybe_unused]] const ssize_t written = ::write(shared->event.get(), &one, sizeof one);
    return true;
  };
  if (work(AI_NUMERICHOST)) return;  // an address needs no name service
  try {
    std::thread([work] { work(0); }).detach();
  } catch (const std::system_error& problem) {
    loop_.forget(shared_->event.get());
    throw Error(Status::unreachable, std::string("cannot start a thread: ") + problem.what());
  }
}

Lookup::~Lookup() { loop_.forget(shared_->event.get()); }

Dialer::Dialer(Loop& loop, Endpoint endpoint, const KeyFile& key, Purpose purpose, Connected connected, Failed failed)
    : loop_(loop),
      endpoint_(std::move(endpoint)),
      key_name_(key.name),
      tls_(TlsContext::client(key.name, key.secret)),
      purpose_(purpose),
      connected_(std::move(connected)),
      failed_(std::move(failed)) {
  try {
    lookup_ = std::make_unique<Lookup>(loop_, endpoint_, [this](std::vector<SocketAddress> addresses, const std::string& problem) {
      addresses_ = std::move(addresses);
      last_problem_ = problem;
      try_next();
    });
  } catch (const Error& problem) {
    // No file descriptor or thread is left. That can pass, so it is a failed attempt like any other.
    last_problem_ = problem.what();
    timer_ = loop_.after(0, [this] { try_next(); });
  }
}

Dialer::~Dialer() {
  drop_socket();
  if (channel_) channel_->set_events({});
}

void Dialer::drop_socket() {
  loop_.cancel(timer_);
  if (!socket_) return;
  loop_.forget(socket_.get());
  socket_.reset();
}

void Dialer::try_next() {
  drop_socket();
  while (next_ < addresses_.size()) {
    const SocketAddress& address = addresses_[next_++];
    socket_ = Fd(::socket(address.family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (!socket_) {
      last_problem_ = error_text(errno);
      continue;
    }
    const int status = ::connect(socket_.get(), reinterpret_cast<const sockaddr*>(address.bytes), address.length);
    if (status == 0 || errno == EINPROGRESS || errno == EINTR) {
      loop_.watch(socket_.get(), EPOLLOUT, [this](std::uint32_t) { connected(); });
      timer_ = loop_.after(kConnectTime, [this] {
        timer_ = {};
        last_problem_ = "no answer";
        try_next();
      });
      return;
    }
    last_problem_ = error_text(errno);
    socket_.reset();
  }
  give_up(Status::unreachable, last_problem_);
}

void Dialer::connected() {
  int error = 0;
  socklen_t length = sizeof error;
  if (::getsockopt(socket_.get(), SOL_SOCKET, SO_ERROR, &error, &length) != 0) error = errno;
  if (error != 0) {
    last_problem_ = error_text(error);
    return try_next();
  }
  loop_.cancel(timer_);
  loop_.forget(socket_.get());
  const int one = 1;
  ::setsockopt(socket_.get(), IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
  channel_ = Channel::create(loop_, std::move(socket_), tls_, false);
  Channel::Events events;
  events.ready = [this] { channel_->send(MessageKind::hello, Hello{kProtocolVersion, purpose_}); };
  events.message = [this](MessageKind kind, const std::string& content) {
    Welcome welcome;
    if (kind != MessageKind::welcome || !decode(content, welcome) || welcome.heartbeat == 0) throw ProtocolError("unknown message");
    const auto channel = std::exchange(channel_, nullptr);
    channel->set_events({});
    channel->set_heartbeat(welcome.heartbeat);
    connected_(channel, welcome);  // may destroy this object
  };
  events.closed = [this](Status status, const std::string& reason) {
    channel_.reset();
    if (status == Status::unreachable && next_ < addresses_.size()) {
      last_problem_ = reason;
      return try_next();
    }
    give_up(status, reason == Channel::kKeyRefused ? "the key '" + key_name_ + "' is unknown there or wrong" : reason);
  };
  channel_->start(std::move(events));
}

void Dialer::give_up(Status status, const std::string& reason) {
  failed_(status, "server " + endpoint_.text() + ": " + reason);  // may destroy this object
}

}  // namespace vitefa
