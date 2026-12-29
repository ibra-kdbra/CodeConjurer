#pragma once

#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "agent/agent.h"
#include "net/dialer.h"
#include "server/server.h"
#include "temporary_directory.h"

namespace vitefa::test {

// Stands still until a test moves it.
class ManualClock : public Clock {
 public:
  std::int64_t monotonic() override { return now_; }
  std::int64_t wall() override { return wall_ + now_; }
  void advance(std::int64_t milliseconds) { now_ += milliseconds; }
  void set_wall(std::int64_t wall) { wall_ = wall; }

 private:
  std::int64_t now_ = 1000000;
  std::int64_t wall_ = 1773480413000;
};

inline bool run_until(Loop& loop, const std::function<bool()>& condition, int limit_ms = 20000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(limit_ms);
  while (!condition()) {
    if (std::chrono::steady_clock::now() > end) return false;
    loop.run_once(2);
  }
  return true;
}

inline std::string secret_of(const std::string& name) {
  std::string secret = name;
  secret.resize(32, '#');
  return secret;
}

inline KeyFile key_of(const std::string& name) { return {name, secret_of(name)}; }

// A store with one key for each role: admin, reader, agent, follower; reader1 and agent1 are limited to "shop".
inline void make_store(const std::string& path, std::uint64_t id = 7) {
  ::mkdir(path.c_str(), 0700);
  DiskDirectory directory(path);
  StoreInfo info;
  info.id = id;
  info.server_name = "main";
  std::vector<Key> keys;
  for (const Role role : {Role::admin, Role::reader, Role::agent, Role::follower}) {
    keys.push_back({role_name(role), role, {}, secret_of(role_name(role)), 0});
  }
  keys.push_back({"reader1", Role::reader, {"shop"}, secret_of("reader1"), 0});
  keys.push_back({"agent1", Role::agent, {"shop"}, secret_of("agent1"), 0});
  Store::create(directory, info, keys);
}

inline std::string write_key(const TemporaryDirectory& directory, const std::string& name) {
  const std::string path = directory / (name + ".key");
  write_text(path, format_key_file(key_of(name)));
  ::chmod(path.c_str(), 0600);
  return path;
}

inline ServerConfig server_config(const std::string& store) {
  ServerConfig config;
  config.store = store;
  config.listen = {{"127.0.0.1", 0}};
  config.max_connections = 2000;
  config.max_environment_size = 64 << 20;
  config.history = 1000;
  config.heartbeat = 15000;
  config.log_level = LogLevel::error;
  return config;
}

inline AgentConfig agent_config(const TemporaryDirectory& directory, const std::string& name, std::vector<Endpoint> servers,
                                const std::string& environment = "shop") {
  AgentConfig config;
  config.servers = std::move(servers);
  config.environment = environment;
  config.key_file = write_key(directory, "agent");
  config.name = name;
  config.shm_file = directory / (name + ".shm");
  config.shm_mode = 0600;
  config.cache_file = directory / (name + ".cache");
  config.on_change_timeout = 30000;
  config.takeover_delay = 60000;
  config.log_level = LogLevel::error;
  return config;
}

// A connection that a test drives message by message.
class Peer {
 public:
  Peer(Loop& loop, const Endpoint& server, const std::string& key, Purpose purpose) : Peer(loop, server, key_of(key), purpose) {}
  Peer(Loop& loop, const Endpoint& server, const KeyFile& key, Purpose purpose) : loop_(loop) {
    dialer_ = std::make_unique<Dialer>(
        loop, server, key, purpose,
        [this](std::shared_ptr<Channel> opened, const Welcome& greeting) {
          channel = std::move(opened);
          welcome = greeting;
          channel->set_max_message(std::size_t{1} << 30);
          Channel::Events events;
          events.message = [this](MessageKind kind, std::string content) { messages.emplace_back(kind, std::move(content)); };
          events.closed = [this](Status status, const std::string& reason) {
            closed = true;
            close_status = status;
            close_reason = reason;
          };
          channel->set_events(std::move(events));
        },
        [this](Status status, const std::string& reason) {
          closed = true;
          close_status = status;
          close_reason = reason;
        });
  }
  ~Peer() {
    if (channel) channel->set_events({});
  }
  bool connect() {
    return run_until(loop_, [this] { return channel != nullptr || closed; }) && channel != nullptr;
  }
  // The next message that arrives.
  std::pair<MessageKind, std::string> receive() {
    if (!run_until(loop_, [this] { return !messages.empty() || closed; }) || messages.empty()) return {MessageKind::alive, ""};
    auto result = std::move(messages.front());
    messages.erase(messages.begin());
    return result;
  }
  template <class Request>
  std::pair<MessageKind, std::string> ask(MessageKind kind, const Request& request) {
    channel->send(kind, request);
    return receive();
  }
  // Changes one setting and returns the revision, or 0 if it was refused.
  std::uint64_t set(const std::string& name, const std::string& value, const std::string& environment = "shop") {
    ChangeRequest request;
    request.environment = environment;
    Edit edit;
    edit.name = name;
    edit.value = value;
    request.edits.push_back(edit);
    Done done;
    const auto answer = ask(MessageKind::change, request);
    return answer.first == MessageKind::done && decode(answer.second, done) ? done.revision : 0;
  }
  bool environment(MessageKind kind, const std::string& name) {
    return ask(kind, NameRequest{name, "", true}).first == MessageKind::done;
  }

  std::shared_ptr<Channel> channel;
  Welcome welcome;
  std::vector<std::pair<MessageKind, std::string>> messages;
  bool closed = false;
  Status close_status = Status::ok;
  std::string close_reason;

 private:
  Loop& loop_;
  std::unique_ptr<Dialer> dialer_;
};

// What an agent has published, read as an application would.
inline bool published(const std::string& path, const std::string& environment, SettingSet& settings, Position& position) {
  ImageContact contact;
  return read_image(path, environment, position, settings, contact);
}
inline std::string published_value(const std::string& path, const std::string& name, const std::string& environment = "shop") {
  SettingSet settings;
  Position position;
  if (!published(path, environment, settings, position)) return "(unreadable)";
  const SettingPtr setting = find_setting(settings, name);
  return setting ? setting->value : "(missing)";
}

// A TCP proxy in the same loop. The handler decides for every connection what happens to its bytes.
class Proxy {
 public:
  struct Link {
    Fd client;
    Fd server;
    std::uint64_t to_client = 0;
    std::uint64_t to_server = 0;
    std::string waiting_for_client;
    std::string waiting_for_server;
    bool closed = false;
  };
  // Called with the bytes that have just arrived; may cut the link by returning false, or change the text.
  using Handler = std::function<bool(Link&, std::string& bytes, bool from_server)>;

  Proxy(Loop& loop, std::uint16_t target, Handler handler) : loop_(loop), target_(target), handler_(std::move(handler)) {
    listener_ = Fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    sockaddr_in address = loopback(0);
    socklen_t length = sizeof address;
    if (::bind(listener_.get(), reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 || ::listen(listener_.get(), 256) != 0 ||
        ::getsockname(listener_.get(), reinterpret_cast<sockaddr*>(&address), &length) != 0) {
      throw std::runtime_error("no port for a proxy");
    }
    port_ = ntohs(address.sin_port);
    loop_.watch(listener_.get(), EPOLLIN, [this](std::uint32_t) { accept_all(); });
  }
  ~Proxy() {
    loop_.forget(listener_.get());
    for (const auto& link : links_) close(*link);
  }
  Endpoint endpoint() const { return {"127.0.0.1", port_}; }
  void set_target(std::uint16_t port) { target_ = port; }
  void cut_all() {
    for (const auto& link : links_) close(*link);
  }
  // Sends bytes that the handler has kept back.
  void deliver(Link& link, const std::string& bytes, bool to_client) { send(link, bytes, to_client); }
  const std::vector<std::shared_ptr<Link>>& links() const { return links_; }

 private:
  static sockaddr_in loopback(std::uint16_t port) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return address;
  }
  void accept_all() {
    while (true) {
      Fd client(::accept4(listener_.get(), nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK));
      if (!client) return;
      auto link = std::make_shared<Link>();
      link->client = std::move(client);
      link->server = Fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
      const sockaddr_in address = loopback(target_);
      if (::connect(link->server.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0) continue;
      links_.push_back(link);
      loop_.watch(link->client.get(), EPOLLIN, [this, link](std::uint32_t) { forward(*link, false); });
      loop_.watch(link->server.get(), EPOLLIN, [this, link](std::uint32_t) { forward(*link, true); });
    }
  }
  void forward(Link& link, bool from_server) {
    char buffer[65536];
    const ssize_t count = ::recv(from_server ? link.server.get() : link.client.get(), buffer, sizeof buffer, MSG_DONTWAIT);
    if (count < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (count <= 0) return close(link);
    std::string bytes(buffer, static_cast<std::size_t>(count));
    const bool go_on = handler_ == nullptr || handler_(link, bytes, from_server);
    send(link, bytes, from_server);
    if (!go_on) close(link);
  }
  void send(Link& link, const std::string& bytes, bool to_client) {
    std::size_t done = 0;
    while (done < bytes.size() && !link.closed) {
      const ssize_t count = ::send(to_client ? link.client.get() : link.server.get(), bytes.data() + done, bytes.size() - done, MSG_NOSIGNAL);
      if (count < 0 && (errno == EAGAIN || errno == EINTR)) {
        // The other side is in this very loop and can not read now; give it a turn.
        loop_.run_once(0);
        continue;
      }
      if (count < 0) return close(link);
      done += static_cast<std::size_t>(count);
    }
    (to_client ? link.to_client : link.to_server) += done;
  }
  void close(Link& link) {
    if (link.closed) return;
    link.closed = true;
    loop_.forget(link.client.get());
    loop_.forget(link.server.get());
    link.client.reset();
    link.server.reset();
  }

  Loop& loop_;
  Fd listener_;
  std::uint16_t port_ = 0;
  std::uint16_t target_;
  Handler handler_;
  std::vector<std::shared_ptr<Link>> links_;
};

}  // namespace vitefa::test
