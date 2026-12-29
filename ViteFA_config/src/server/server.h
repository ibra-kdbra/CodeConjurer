#pragma once

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/config.h"
#include "core/store.h"
#include "net/channel.h"
#include "net/dialer.h"
#include "server/replica.h"
#include "system/file.h"
#include "system/log.h"

namespace vitefa {

// A primary or follower. The constructor opens the store and all ports or throws Error.
class Server {
 public:
  Server(Loop& loop, const ServerConfig& config, Log& log);
  ~Server();
  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;

  const std::vector<Endpoint>& addresses() const { return addresses_; }
  const Store& store() const { return *store_; }

  // Takes over what can change while running and returns the names of the options that need a new start.
  std::vector<std::string> reconfigure(const ServerConfig& config);
  // Accepts nothing new, lets running answers leave for at most five seconds, then calls `done`.
  void shut_down(std::function<void()> done);

 private:
  struct Session;
  using SessionPtr = std::shared_ptr<Session>;
  using ItemList = std::shared_ptr<const std::vector<Change>>;
  struct Prepared {
    Position from;
    Position target;
    bool complete = false;
    ItemList items;
  };

  void open_ports();
  void watch_ports(bool watch);
  void on_connection(int listener);
  bool make_room();
  void forget_done_logins();
  void on_message(Session& session, MessageKind kind, const std::string& content);
  void on_hello(Session& session, const std::string& content);
  void on_request(Session& session, MessageKind kind, const std::string& content);
  void on_agent_message(Session& session, MessageKind kind, const std::string& content);
  void on_follower_message(Session& session, MessageKind kind, const std::string& content);
  void on_closed(Channel* channel, Status status, const std::string& reason);
  void on_touched(const Database::Touched& touched);
  void check_key(Session& session);
  void serve(Session& session);
  void serve_agent(Session& session);
  void serve_watcher(Session& session);
  void serve_follower(Session& session);
  void send_update(Session& session, const Difference& difference);
  void require_primary() const;
  const Environment& readable(const Session& session, const std::string& environment) const;
  EnvironmentInfo describe(const Environment& environment) const;
  AgentList list_agents(const Session& session, const std::string& environment) const;
  ServerStatus status(const Session& session) const;
  void check_shut_down();

  Loop& loop_;
  ServerConfig config_;
  Log& log_;
  Fd lock_;
  std::unique_ptr<DiskDirectory> directory_;
  std::unique_ptr<Store> store_;
  std::unique_ptr<Replica> replica_;
  std::shared_ptr<TlsContext> tls_;
  std::vector<Fd> listeners_;
  std::vector<Endpoint> addresses_;
  bool ports_watched_ = false;
  Loop::Timer port_timer_;
  std::unordered_map<Channel*, SessionPtr> sessions_;
  std::size_t logins_ = 0;  // connections that have not said who they are
  struct Pending {
    std::weak_ptr<Session> session;
    std::int64_t since;
  };
  std::deque<Pending> pending_;  // these connections in the order of their arrival, and some that have logged in or gone
  Loop::Timer room_timer_;
  std::map<std::string, Prepared> prepared_;
  std::int64_t started_ = 0;
  std::int64_t last_full_warning_ = 0;
  std::function<void()> shut_down_done_;
  std::int64_t shut_down_limit_ = 0;
  Loop::Timer shut_down_timer_;
};

}  // namespace vitefa
