#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/config.h"
#include "net/channel.h"

namespace vitefa {

// An address as the system calls use it.
struct SocketAddress {
  alignas(8) char bytes[128] = {};
  unsigned length = 0;
  int family = 0;
};
std::string address_text(const SocketAddress& address);

// Asks the name service in a thread of its own, because an answer can take many seconds. The callback is called in the
// loop, or never if the returned object is destroyed before.
class Lookup {
 public:
  using Result = std::function<void(std::vector<SocketAddress>, const std::string& problem)>;
  Lookup(Loop& loop, const Endpoint& endpoint, Result result);
  ~Lookup();
  Lookup(const Lookup&) = delete;
  Lookup& operator=(const Lookup&) = delete;

 private:
  struct Shared;
  Loop& loop_;
  std::shared_ptr<Shared> shared_;
};
std::vector<SocketAddress> resolve(const Endpoint& endpoint, bool passive);  // waits; throws Error(unreachable)

// Opens one connection: name, all of its addresses in turn, encryption, greeting. Exactly one of the two callbacks is
// called, unless the object is destroyed before.
class Dialer {
 public:
  static constexpr std::int64_t kConnectTime = 5000;
  using Connected = std::function<void(std::shared_ptr<Channel>, const Welcome&)>;
  using Failed = std::function<void(Status, const std::string&)>;

  Dialer(Loop& loop, Endpoint endpoint, const KeyFile& key, Purpose purpose, Connected connected, Failed failed);
  ~Dialer();
  Dialer(const Dialer&) = delete;
  Dialer& operator=(const Dialer&) = delete;

 private:
  void try_next();
  void connected();
  void give_up(Status status, const std::string& reason);
  void drop_socket();

  Loop& loop_;
  Endpoint endpoint_;
  std::string key_name_;
  std::shared_ptr<TlsContext> tls_;
  Purpose purpose_;
  Connected connected_;
  Failed failed_;
  std::unique_ptr<Lookup> lookup_;
  std::vector<SocketAddress> addresses_;
  std::size_t next_ = 0;
  std::string last_problem_;
  Fd socket_;
  Loop::Timer timer_;
  std::shared_ptr<Channel> channel_;
};

}  // namespace vitefa
