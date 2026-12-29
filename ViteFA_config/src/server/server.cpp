#include "server/server.h"

#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <tuple>

#include "core/text.h"
#include "version.h"

namespace vitefa {
namespace {

constexpr std::size_t kMaxLogins = 512;
constexpr std::int64_t kLoginGrace = 500;  // no login is thrown out for another one before this time
constexpr std::size_t kSmallMessage = std::size_t{1} << 16;
constexpr std::size_t kMaxPattern = 1024;
constexpr std::size_t kMessageReserve = std::size_t{64} << 20;  // names, types and lengths of a very large request
constexpr std::int64_t kShutDownTime = 5000;
constexpr std::uint64_t kSpareFiles = kMaxLogins + 64;
constexpr std::size_t kFollowerPortion = std::size_t{4} << 20;

template <class T>
T read(const std::string& content) {
  T value;
  if (!decode(content, value)) throw ProtocolError("unknown message");
  return value;
}

ChangeLine line_of(const Change& change) {
  ChangeLine line;
  line.name = change.name();
  if (change.before) line.before = NewValue{change.before->type, change.before->value};
  if (change.after) line.after = NewValue{change.after->type, change.after->value};
  return line;
}

CommitLine line_of(const Commit& commit, const std::string& only_name) {
  CommitLine line{commit.revision, commit.time, commit.admin, commit.comment, {}};
  for (const Change& change : commit.changes) {
    if (only_name.empty() || change.name() == only_name) line.changes.push_back(line_of(change));
  }
  return line;
}

bool touches(const Commit& commit, const std::string& name) {
  return name.empty() || std::any_of(commit.changes.begin(), commit.changes.end(), [&](const Change& c) { return c.name() == name; });
}

// Makes room for the connections, as far as the system allows.
void raise_file_limit(std::uint64_t wanted, Log& log) {
  rlimit limit{};
  if (::getrlimit(RLIMIT_NOFILE, &limit) != 0 || limit.rlim_cur >= wanted + kSpareFiles) return;
  limit.rlim_cur = std::min<rlim_t>(limit.rlim_max, wanted + kSpareFiles);
  ::setrlimit(RLIMIT_NOFILE, &limit);
  ::getrlimit(RLIMIT_NOFILE, &limit);
  if (limit.rlim_cur < wanted + kSpareFiles) {
    log.warning("the system allows " + std::to_string(limit.rlim_cur) + " open files, which is too few for max_connections = " +
                std::to_string(wanted));
  }
}

}  // namespace

struct Server::Session {
  std::shared_ptr<Channel> channel;
  std::string address;
  bool greeted = false;
  Key key;
  Purpose purpose = Purpose::administration;
  std::int64_t since = 0;

  // agent
  bool following = false;
  bool answered = false;
  bool accept_lower = false;
  bool told_missing = false;
  std::string agent_name;
  Position sent;
  Confirm confirmed{{}, 0, AgentState::waiting};

  // agent and watcher
  std::string environment;

  // watcher
  bool watching = false;
  std::string watched_name;
  Position watched;

  // follower
  bool replicating = false;
  bool resume_planned = false;
  std::uint64_t sequence = 0;
  std::unique_ptr<SnapshotSource> snapshot;
};

Server::Server(Loop& loop, const ServerConfig& config, Log& log) : loop_(loop), config_(config), log_(log), started_(loop.now()) {
  const bool follower = config.role == ServerRole::follower;
  KeyFile key;
  if (follower) {
    key = read_key_file(config.key_file);
    if (::mkdir(config.store.c_str(), 0700) != 0 && errno != EEXIST) {
      throw Error(Status::refused, "cannot create store '" + config.store + "': " + error_text(errno));
    }
  }
  directory_ = std::make_unique<DiskDirectory>(config.store);
  try {
    if (!follower && !Store::exists(*directory_)) {
      throw Error(Status::refused, "there is no store at '" + directory_->path(Store::kFile) + "'; create one with: vitefa init '" +
                                       config.store + "' --name NAME");
    }
    lock_ = lock_file(directory_->path("lock"));
    if (!lock_) throw Error(Status::refused, "store '" + config.store + "' is in use by another server");
    if (follower && !Store::exists(*directory_)) {
      StoreInfo info;
      info.id = random_number() | 1;
      info.role = ServerRole::follower;
      info.server_name = key.name;
      Store::create(*directory_, info, {});
    }
  } catch (const StorageError& problem) {
    throw Error(Status::refused, problem.what());
  }
  store_ = std::make_unique<Store>(*directory_, Rules{config.history, config.max_environment_size}, random_number);
  for (const std::string& warning : store_->warnings()) log_.warning(warning);
  if (store_->data().info().role != config.role) {
    throw Error(Status::refused, follower ? "store '" + config.store + "' belongs to a primary; a follower needs a directory of its own"
                                          : "store '" + config.store + "' belongs to a follower; to turn it into a primary use: vitefa promote --store '" +
                                                config.store + "' --yes");
  }
  store_->set_observer([this](const Database::Touched& touched) { on_touched(touched); });
  raise_file_limit(config.max_connections, log_);
  tls_ = TlsContext::server([this](const std::string& name) -> std::optional<std::string> {
    const Key* found = store_->data().find_key(name);
    return found ? std::optional<std::string>(found->secret) : std::nullopt;
  });
  open_ports();
  if (follower) replica_ = std::make_unique<Replica>(loop_, *config.primary, key, *store_, log_);
}

Server::~Server() {
  loop_.cancel(port_timer_);
  loop_.cancel(room_timer_);
  loop_.cancel(shut_down_timer_);
  watch_ports(false);
  replica_.reset();
  const auto sessions = std::move(sessions_);
  sessions_.clear();
  for (const auto& entry : sessions) {
    entry.second->channel->set_events({});
    entry.second->channel->fail(Status::ok, "");
  }
}

void Server::open_ports() {
  std::string skipped;
  for (const Endpoint& endpoint : config_.listen) {
    for (const SocketAddress& address : resolve(endpoint, true)) {
      const std::string shown = address_text(address);
      const auto problem = [&](const char* action) {
        const int error = errno;
        const std::string text = std::string("cannot ") + action + " " + shown + ": " + error_text(error);
        const bool no_ipv6 = address.family == AF_INET6 && (error == EAFNOSUPPORT || error == EADDRNOTAVAIL);
        if (!config_.default_listen || !no_ipv6) throw Error(Status::refused, text);
        skipped = text;
      };
      Fd socket(::socket(address.family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
      if (!socket) {
        problem("open a socket for");
        continue;
      }
      const int one = 1;
      ::setsockopt(socket.get(), SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
      if (address.family == AF_INET6) ::setsockopt(socket.get(), IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof one);
      if (::bind(socket.get(), reinterpret_cast<const sockaddr*>(address.bytes), address.length) != 0) {
        problem("listen on");
        continue;
      }
      if (::listen(socket.get(), 1024) != 0) {
        problem("listen on");
        continue;
      }
      SocketAddress bound = address;
      socklen_t length = sizeof bound.bytes;
      ::getsockname(socket.get(), reinterpret_cast<sockaddr*>(bound.bytes), &length);
      addresses_.push_back(parse_endpoint(address_text(bound)));
      listeners_.push_back(std::move(socket));
    }
  }
  if (listeners_.empty()) throw Error(Status::refused, skipped);
  if (!skipped.empty()) log_.info(skipped);
  watch_ports(true);
}

void Server::watch_ports(bool watch) {
  if (watch == ports_watched_) return;
  ports_watched_ = watch;
  for (const Fd& listener : listeners_) {
    if (watch) {
      loop_.watch(listener.get(), EPOLLIN, [this, fd = listener.get()](std::uint32_t) { on_connection(fd); });
    } else {
      loop_.forget(listener.get());
    }
  }
}

void Server::on_connection(int listener) {
  for (int turn = 0; turn < 64 && ports_watched_; ++turn) {
    if (logins_ >= kMaxLogins && !make_room()) return watch_ports(false);  // until one of them has logged in or was thrown out
    SocketAddress address;
    socklen_t length = sizeof address.bytes;
    Fd socket(::accept4(listener, reinterpret_cast<sockaddr*>(address.bytes), &length, SOCK_CLOEXEC | SOCK_NONBLOCK));
    if (!socket) {
      if (errno == EMFILE || errno == ENFILE || errno == ENOBUFS || errno == ENOMEM) {
        log_.error("cannot accept connections: " + error_text(errno));
        watch_ports(false);
        port_timer_ = loop_.after(500, [this] {
          port_timer_ = {};
          watch_ports(true);
        });
      }
      return;
    }
    // Only who has proved a key counts. Otherwise strangers could keep everybody out by just connecting.
    if (sessions_.size() - logins_ >= config_.max_connections) {
      if (last_full_warning_ == 0 || loop_.now() - last_full_warning_ > 10000) {
        log_.warning("a connection is refused, max_connections = " + std::to_string(config_.max_connections) + " is reached");
        last_full_warning_ = loop_.now();
      }
      continue;
    }
    const int one = 1;
    ::setsockopt(socket.get(), IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    address.length = length;
    sockaddr_storage family{};
    std::memcpy(&family, address.bytes, sizeof family);
    address.family = family.ss_family;

    const auto session = std::make_shared<Session>();
    session->address = address_text(address);
    session->since = loop_.clock().wall();
    session->channel = Channel::create(loop_, std::move(socket), tls_, true);
    Channel* const channel = session->channel.get();
    sessions_[channel] = session;
    ++logins_;
    forget_done_logins();
    pending_.push_back({session, loop_.now()});
    // The callbacks do not own the session, which owns the channel, which owns the callbacks.
    const std::weak_ptr<Session> weak = session;
    Channel::Events events;
    events.message = [this, weak](MessageKind kind, const std::string& content) {
      if (const auto self = weak.lock()) on_message(*self, kind, content);
    };
    events.drained = [this, weak] {
      if (const auto self = weak.lock()) serve(*self);
    };
    events.closed = [this, channel](Status status, const std::string& reason) { on_closed(channel, status, reason); };
    channel->start(std::move(events));
  }
}

// All places for logins are taken. The oldest one that has had enough time gives its place to a new connection, so
// that connections which never say anything do not keep out the others. Real logins take a few packets.
bool Server::make_room() {
  forget_done_logins();
  if (pending_.empty()) return true;
  const std::int64_t wait = pending_.front().since + kLoginGrace - loop_.now();
  if (wait <= 0) {
    pending_.front().session.lock()->channel->fail(Status::unreachable, "no login in time while others are waiting");
    return true;
  }
  if (room_timer_.number == 0) {
    room_timer_ = loop_.after(wait, [this] {
      room_timer_ = {};
      if (port_timer_.number == 0 && !shut_down_done_) watch_ports(true);
    });
  }
  return false;
}

void Server::forget_done_logins() {
  while (!pending_.empty()) {
    const SessionPtr oldest = pending_.front().session.lock();
    if (oldest && !oldest->greeted && oldest->channel->open()) return;
    pending_.pop_front();
  }
}

void Server::on_closed(Channel* channel, Status status, const std::string& reason) {
  const auto found = sessions_.find(channel);
  if (found == sessions_.end()) return;
  const SessionPtr session = found->second;
  sessions_.erase(found);
  if (session->greeted) {
    log_.debug("key '" + session->key.name + "' from " + session->address + " has gone: " + reason);
  } else {
    --logins_;
    const std::string name = channel->peer_key();
    const std::string who = check_key_name(name).empty() ? " as '" + name + "'" : "";
    if (status != Status::ok) log_.warning("login" + who + " from " + session->address + " failed: " + reason);
  }
  if (!ports_watched_ && port_timer_.number == 0 && !shut_down_done_) watch_ports(true);
  if (shut_down_done_) loop_.soon([this] { check_shut_down(); });
}

void Server::on_message(Session& session, MessageKind kind, const std::string& content) {
  if (!session.greeted) {
    if (kind != MessageKind::hello) throw ProtocolError("a greeting was expected");
    return on_hello(session, content);
  }
  switch (session.purpose) {
    case Purpose::administration: return on_request(session, kind, content);
    case Purpose::agent: return on_agent_message(session, kind, content);
    case Purpose::follower: return on_follower_message(session, kind, content);
  }
}

void Server::on_hello(Session& session, const std::string& content) {
  const Hello hello = read<Hello>(content);
  if (hello.version != kProtocolVersion) {
    return session.channel->finish(Status::refused, "this server speaks version " + std::to_string(kProtocolVersion) + " of the protocol, not " +
                                                        std::to_string(hello.version));
  }
  const Key* key = store_->data().find_key(session.channel->peer_key());
  // The proof came earlier than this message, and the name can have got a new key since then.
  if (key == nullptr || key->secret != session.channel->peer_secret()) return session.channel->finish(Status::denied, "the key was deleted");
  const bool allowed = hello.purpose == Purpose::agent      ? key->role == Role::agent
                       : hello.purpose == Purpose::follower ? key->role == Role::follower
                                                            : key->role == Role::admin || key->role == Role::reader;
  if (!allowed) {
    const char* const purpose = hello.purpose == Purpose::agent      ? "an agent"
                                : hello.purpose == Purpose::follower ? "a follower"
                                                                     : "administration";
    return session.channel->finish(Status::denied, "key '" + key->name + "' has the role '" + role_name(key->role) +
                                                       "' and no permission for " + purpose);
  }
  session.key = *key;
  session.purpose = hello.purpose;
  if (sessions_.size() - logins_ >= config_.max_connections) {
    return session.channel->finish(Status::unreachable, "the server has as many connections as it is allowed to");
  }
  session.greeted = true;
  --logins_;
  if (!ports_watched_ && port_timer_.number == 0 && !shut_down_done_) watch_ports(true);
  // A document for `diff` can be as large as an environment.
  const bool documents = key->role == Role::admin || key->role == Role::reader;
  session.channel->set_max_message(documents ? config_.max_environment_size + kMessageReserve : kSmallMessage);
  session.channel->send(MessageKind::welcome,
                        Welcome{store_->data().info().server_name, config_.role, static_cast<std::uint32_t>(config_.heartbeat)});
  session.channel->set_heartbeat(config_.heartbeat);
  log_.debug("key '" + key->name + "' logged in from " + session.address);
}

// ---- Administrators ----

void Server::require_primary() const {
  if (config_.role != ServerRole::primary) {
    throw Error(Status::refused, "this server is a follower and accepts no changes; the primary is " + config_.primary->text());
  }
}

const Environment& Server::readable(const Session& session, const std::string& environment) const {
  if (!session.key.allows(environment)) {
    throw Error(Status::denied, "key '" + session.key.name + "' has no permission for environment '" + printable(environment) + "'");
  }
  return store_->data().require(environment);
}

EnvironmentInfo Server::describe(const Environment& environment) const {
  return {environment.name,  environment.position.revision, environment.base_revision, environment.settings.size(),
          environment.bytes, environment.created,           environment.changed};
}

void Server::on_request(Session& session, MessageKind kind, const std::string& content) {
  if (session.key.role != Role::admin && kind != MessageKind::change && content.size() > kSmallMessage) {
    throw ProtocolError("message with more than " + std::to_string(kSmallMessage) + " bytes");
  }
  Channel& channel = *session.channel;
  const std::string& admin = session.key.name;
  const std::int64_t now = loop_.clock().wall();
  if (session.watching) throw ProtocolError("a request during 'watch'");

  const bool changes_something = kind == MessageKind::add_environment || kind == MessageKind::remove_environment ||
                                 kind == MessageKind::rollback || kind == MessageKind::add_key || kind == MessageKind::remove_key;
  const auto need_admin = [&] {
    if (session.key.role != Role::admin) {
      throw Error(Status::denied, "key '" + admin + "' has the role '" + role_name(session.key.role) + "' and no permission for this");
    }
  };
  const auto done = [&](std::uint64_t revision, bool changed) { channel.send(MessageKind::done, Done{revision, changed}); };

  try {
    if (changes_something) {
      need_admin();
      require_primary();
    }
    switch (kind) {
      case MessageKind::add_environment: {
        const auto request = read<NameRequest>(content);
        store_->add_environment(request.environment, now);
        log_.info("'" + admin + "' created environment " + request.environment);
        return done(0, true);
      }
      case MessageKind::remove_environment: {
        const auto request = read<NameRequest>(content);
        store_->remove_environment(request.environment, request.force);
        log_.info("'" + admin + "' deleted environment " + request.environment);
        return done(0, true);
      }
      case MessageKind::list_environments: {
        read<NameRequest>(content);
        EnvironmentList list;
        for (const auto& entry : store_->data().environments()) {
          if (session.key.allows(entry.first)) list.names.push_back(entry.first);
        }
        return channel.send(MessageKind::environments, list);
      }
      case MessageKind::show_environment:
        return channel.send(MessageKind::environment, describe(readable(session, read<NameRequest>(content).environment)));
      case MessageKind::change: {
        const auto request = read<ChangeRequest>(content);
        if (request.only_show) {
          const Environment& environment = readable(session, request.environment);
          const auto changes = std::make_shared<const std::vector<Change>>(
              store_->data().plan_changes(environment, request.edits, request.prune, now, admin));
          // A list of commits with one member, written so that its changes are not copied before they are sent.
          Encoder head;
          head(std::uint32_t{1}, environment.position.revision, now, admin, request.comment);
          return channel.send_parts(MessageKind::commits, list_producer(head.take(), changes->size(), [changes](std::size_t i) {
                                      return line_of((*changes)[i]);
                                    }));
        }
        need_admin();
        require_primary();
        const ChangeResult result = store_->change(request.environment, request.edits, request.prune, now, admin, request.comment);
        if (!result.changes.empty()) {
          std::uint64_t bytes = 0;
          for (const Change& change : result.changes) bytes += change.after ? change.after->bytes() : 0;
          log_.info("'" + admin + "' changed " + (result.changes.size() == 1 ? result.changes[0].name() : std::to_string(result.changes.size()) + " settings") +
                    " in " + request.environment + ", revision " + std::to_string(result.revision) + ", " + std::to_string(bytes) + " bytes");
        }
        return done(result.revision, !result.changes.empty());
      }
      case MessageKind::get: {
        const auto request = read<NameRequest>(content);
        const Environment& environment = readable(session, request.environment);
        const SettingPtr setting = find_setting(environment.settings, request.name);
        if (!setting) {
          throw Error(Status::missing, "setting '" + printable(request.name) + "' does not exist in environment '" + request.environment + "'");
        }
        return channel.send(MessageKind::settings, SettingList{environment.position.revision, {*setting}});
      }
      case MessageKind::list: {
        const auto request = read<ListRequest>(content);
        const Environment& environment = readable(session, request.environment);
        const auto list = std::make_shared<std::vector<SettingPtr>>();
        if (request.pattern.size() > kMaxPattern) {
          throw Error(Status::refused, "a pattern can have " + std::to_string(kMaxPattern) + " bytes at most");
        }
        const Glob pattern(request.pattern.empty() ? "*" : request.pattern);
        for (const SettingPtr& setting : environment.settings) {
          if (request.limit != 0 && list->size() >= request.limit) break;
          if (pattern.matches(setting->name)) list->push_back(setting);
        }
        return channel.send_parts(MessageKind::settings,
                                  list_producer(encode(environment.position.revision), list->size(), [list, names = request.names_only](std::size_t i) {
                                    Setting setting = *(*list)[i];
                                    if (names) setting.value.clear();
                                    return setting;
                                  }));
      }
      case MessageKind::history: {
        const auto request = read<HistoryRequest>(content);
        const Environment& environment = readable(session, request.environment);
        const auto list = std::make_shared<std::vector<CommitPtr>>();
        for (auto commit = environment.history.rbegin(); commit != environment.history.rend(); ++commit) {
          if (request.limit != 0 && list->size() >= request.limit) break;
          if (touches(**commit, request.name)) list->push_back(*commit);
        }
        return channel.send_parts(MessageKind::commits, list_producer({}, list->size(), [list, name = request.name](std::size_t i) {
                                    return line_of(*(*list)[i], name);
                                  }));
      }
      case MessageKind::rollback: {
        const auto request = read<RollbackRequest>(content);
        const ChangeResult result = store_->rollback(request.environment, request.revision, now, admin, request.comment);
        if (!result.changes.empty()) {
          log_.info("'" + admin + "' rolled " + request.environment + " back to revision " + std::to_string(request.revision) + ", revision " +
                    std::to_string(result.revision));
        }
        return done(result.revision, !result.changes.empty());
      }
      case MessageKind::watch: {
        const auto request = read<NameRequest>(content);
        session.watched = readable(session, request.environment).position;
        session.environment = request.environment;
        session.watched_name = request.name;
        session.watching = true;
        return done(session.watched.revision, false);
      }
      case MessageKind::list_agents: {
        const auto request = read<NameRequest>(content);
        if (!request.environment.empty()) readable(session, request.environment);
        return channel.send(MessageKind::agents, list_agents(session, request.environment));
      }
      case MessageKind::status:
        read<NameRequest>(content);
        return channel.send(MessageKind::server_status, status(session));
      case MessageKind::add_key: {
        auto key = read<Key>(content);
        key.created = now;
        store_->add_key(key);
        log_.info("'" + admin + "' created key '" + key.name + "' with the role '" + role_name(key.role) + "'");
        return done(0, true);
      }
      case MessageKind::list_keys: {
        read<NameRequest>(content);
        need_admin();
        KeyList list;
        for (const auto& entry : store_->data().keys()) {
          list.keys.push_back(entry.second);
          list.keys.back().secret.clear();
        }
        return channel.send(MessageKind::keys, list);
      }
      case MessageKind::remove_key: {
        const auto request = read<NameRequest>(content);
        if (request.name == admin) {
          throw Error(Status::refused, "key '" + admin + "' is the one that this command uses; delete it with another one");
        }
        store_->remove_key(request.name);
        log_.info("'" + admin + "' deleted key '" + request.name + "'");
        return done(0, true);
      }
      default: throw ProtocolError("unknown message");
    }
  } catch (const Error& problem) {
    const bool only_primary = problem.status() == Status::refused && config_.role != ServerRole::primary;
    channel.send(MessageKind::failure, Refusal{problem.status(), problem.what(), only_primary});
  }
}

AgentList Server::list_agents(const Session& session, const std::string& environment) const {
  AgentList list;
  for (const auto& entry : sessions_) {
    const Session& agent = *entry.second;
    if (!agent.following || !session.key.allows(agent.environment)) continue;
    if (!environment.empty() && agent.environment != environment) continue;
    AgentLine line;
    line.name = agent.agent_name;
    line.address = agent.address;
    line.environment = agent.environment;
    line.revision = agent.confirmed.published_revision;
    line.since = agent.since;
    line.state = agent.confirmed.state;
    const Environment* known = store_->data().find(agent.environment);
    if (known == nullptr) line.state = AgentState::no_environment;
    line.behind = known != nullptr && (agent.confirmed.position != known->position || agent.confirmed.state != AgentState::ok);
    list.agents.push_back(line);
  }
  std::sort(list.agents.begin(), list.agents.end(), [](const AgentLine& a, const AgentLine& b) {
    return std::tie(a.environment, a.name, a.address) < std::tie(b.environment, b.name, b.address);
  });
  return list;
}

ServerStatus Server::status(const Session& session) const {
  ServerStatus result;
  result.name = store_->data().info().server_name;
  result.role = config_.role;
  result.version = kVersion;
  result.uptime = loop_.now() - started_;
  result.connections = sessions_.size();
  if (replica_) {
    result.primary = replica_->primary().text();
    result.primary_connected = replica_->connected();
    result.records_behind = replica_->records_behind();
    result.primary_contact = replica_->last_contact();
  }
  for (const auto& entry : store_->data().environments()) {
    if (session.key.allows(entry.first)) result.environments.push_back(describe(entry.second));
  }
  return result;
}

// ---- Agents, watchers and followers ----

void Server::on_agent_message(Session& session, MessageKind kind, const std::string& content) {
  if (kind == MessageKind::confirm && session.following) {
    session.confirmed = read<Confirm>(content);
    return;
  }
  if (kind != MessageKind::follow || session.following) throw ProtocolError("unknown message");
  const Follow request = read<Follow>(content);
  if (!check_environment_name(request.environment).empty() || !check_plain_text("name", request.agent_name, kMaxAgentName).empty()) {
    throw ProtocolError("wrong name");
  }
  if (!session.key.allows(request.environment)) {
    return session.channel->finish(Status::denied, "key '" + session.key.name + "' has no permission for environment '" + request.environment + "'");
  }
  session.following = true;
  session.environment = request.environment;
  session.agent_name = request.agent_name;
  session.sent = request.position;
  session.accept_lower = request.accept_lower;
  log_.debug("agent '" + request.agent_name + "' from " + session.address + " follows " + request.environment + " from revision " +
             std::to_string(request.position.revision));
  serve_agent(session);
}

void Server::on_follower_message(Session& session, MessageKind kind, const std::string& content) {
  if (kind != MessageKind::replicate || session.replicating) throw ProtocolError("unknown message");
  const Replicate request = read<Replicate>(content);
  if (config_.role != ServerRole::primary) return session.channel->finish(Status::refused, "this server is a follower itself");
  const StoreInfo& info = store_->data().info();
  if (request.store_id != 0 && request.store_id != info.id) {
    return session.channel->finish(Status::refused, "the store of this follower belongs to another installation; start it with an empty directory");
  }
  session.replicating = true;
  session.sequence = request.sequence;
  const auto& recent = store_->recent();
  const bool current = request.sequence == info.sequence && request.tag == info.tag && request.store_id != 0;
  const bool known = std::any_of(recent.begin(), recent.end(), [&](const Store::Recent& r) { return r.sequence == request.sequence && r.tag == request.tag; });
  if (!current && !known) session.snapshot = std::make_unique<SnapshotSource>(store_->data());
  RecordMessage first;
  first.newest = info.sequence;
  first.phase = session.snapshot ? RecordPhase::state_begin : RecordPhase::current;
  session.channel->send(MessageKind::record, first);
  log_.info("follower '" + session.key.name + "' from " + session.address + (session.snapshot ? " gets the complete state" : " goes on after record " + std::to_string(request.sequence)));
  serve_follower(session);
}

void Server::on_touched(const Database::Touched& touched) {
  using What = Database::Touched::What;
  if (touched.what == What::environment) prepared_.erase(touched.name);
  if (touched.what == What::everything) prepared_.clear();
  // Serving a session never changes the list of sessions: channels report their end later.
  for (const auto& entry : sessions_) {
    Session& session = *entry.second;
    if (!session.greeted) continue;
    if (touched.what != What::environment) check_key(session);
    if (session.replicating || touched.what == What::everything || session.environment == touched.name) serve(session);
  }
}

void Server::check_key(Session& session) {
  const Key* key = store_->data().find_key(session.key.name);
  if (key != nullptr && key->secret == session.key.secret) return;
  session.channel->finish(Status::denied, "key '" + session.key.name + "' was deleted");
  // Somebody who does not read must not keep the connection open.
  loop_.after(2000, [weak = std::weak_ptr<Channel>(session.channel)] {
    if (const auto channel = weak.lock()) channel->fail(Status::denied, "the key was deleted");
  });
}

void Server::serve(Session& session) {
  if (!session.channel->idle() || !session.channel->open()) return;
  if (session.following) serve_agent(session);
  if (session.watching) serve_watcher(session);
  if (session.replicating) serve_follower(session);
}

// A connection that still has something to send is left alone. When it is done, it gets the difference to what is
// current then, so a slow reader costs one message of memory and not a growing queue.
void Server::serve_agent(Session& session) {
  if (!session.channel->idle()) return;
  const Difference difference = compare_state(store_->data(), session.environment, session.sent);
  switch (difference.kind) {
    case Difference::Kind::current:
      if (!session.answered) send_update(session, difference);
      break;
    case Difference::Kind::changes:
    case Difference::Kind::complete: send_update(session, difference); break;
    case Difference::Kind::behind:
      if (session.accept_lower) {
        session.sent = {};
        session.accept_lower = false;
        return serve_agent(session);
      }
      session.following = false;
      session.channel->send(MessageKind::lower_state, LowerState{difference.target});
      session.channel->finish(Status::refused, "this server has an older state");
      return;
    case Difference::Kind::missing:
      if (!session.told_missing) session.channel->send(MessageKind::no_environment, LowerState{});
      session.told_missing = true;
      session.sent = {};
      break;
  }
  session.answered = true;
}

void Server::send_update(Session& session, const Difference& difference) {
  Prepared& prepared = prepared_[session.environment];
  const bool complete = difference.kind == Difference::Kind::complete;
  const bool usable = prepared.items && prepared.target == difference.target && prepared.complete == complete && (complete || prepared.from == session.sent);
  if (!usable) {
    auto items = std::make_shared<std::vector<Change>>(difference.changes);
    if (complete) {
      for (const SettingPtr& setting : store_->data().require(session.environment).settings) items->push_back({nullptr, setting});
    }
    prepared = {session.sent, difference.target, complete, std::move(items)};
  }
  Encoder head;
  head(complete, session.sent, difference.target);
  session.channel->send_parts(MessageKind::update, list_producer(head.take(), prepared.items->size(), [items = prepared.items](std::size_t i) {
                                const Change& change = (*items)[i];
                                UpdateItem item;
                                item.name = change.name();
                                item.removed = change.after == nullptr;
                                if (change.after) {
                                  item.type = change.after->type;
                                  item.revision = change.after->revision;
                                  item.value = change.after->value;
                                }
                                return item;
                              }));
  session.sent = difference.target;
  session.told_missing = false;
}

void Server::serve_watcher(Session& session) {
  if (!session.channel->idle()) return;
  const Environment* environment = store_->data().find(session.environment);
  if (environment == nullptr || environment->position.identity != session.watched.identity) {
    session.watching = false;
    return session.channel->finish(Status::missing, "environment '" + session.environment + "' was deleted");
  }
  const auto list = std::make_shared<std::vector<CommitPtr>>();
  for (auto commit = environment->history.rbegin(); commit != environment->history.rend(); ++commit) {
    if ((*commit)->revision <= session.watched.revision) break;
    if (touches(**commit, session.watched_name)) list->push_back(*commit);
  }
  std::reverse(list->begin(), list->end());
  session.watched = environment->position;
  if (list->empty()) return;
  session.channel->send_parts(MessageKind::commits, list_producer({}, list->size(), [list, name = session.watched_name](std::size_t i) {
                                return line_of(*(*list)[i], name);
                              }));
}

void Server::serve_follower(Session& session) {
  std::size_t portion = 0;
  while (session.channel->idle() && session.channel->open()) {
    if (portion > kFollowerPortion) {  // the others want something, too
      if (session.resume_planned) return;
      session.resume_planned = true;
      loop_.soon([this, weak = std::weak_ptr<Channel>(session.channel)] {
        const auto channel = weak.lock();
        const auto found = channel ? sessions_.find(channel.get()) : sessions_.end();
        if (found == sessions_.end()) return;
        found->second->resume_planned = false;
        serve_follower(*found->second);
      });
      return;
    }
    RecordMessage message;
    message.newest = store_->data().info().sequence;
    if (session.snapshot) {
      if (session.snapshot->next(message.record)) {
        message.phase = RecordPhase::state_part;
      } else {
        message.phase = RecordPhase::state_end;
        session.sequence = session.snapshot->info().sequence;
        session.snapshot.reset();
      }
    } else {
      if (session.sequence >= message.newest) return;
      const auto& recent = store_->recent();
      if (recent.empty() || recent.front().sequence > session.sequence + 1) {
        session.snapshot = std::make_unique<SnapshotSource>(store_->data());
        message.phase = RecordPhase::state_begin;
      } else {
        const Store::Recent& next = recent[session.sequence + 1 - recent.front().sequence];
        message.phase = RecordPhase::change;
        message.record = *next.record;
        session.sequence = next.sequence;
      }
    }
    portion += message.record.size();
    session.channel->send(MessageKind::record, message);
  }
}

// ---- Service ----

std::vector<std::string> Server::reconfigure(const ServerConfig& config) {
  std::vector<std::string> fixed;
  const auto compare = [&](const char* name, bool same) {
    if (!same) fixed.emplace_back(name);
  };
  compare("role", config.role == config_.role);
  compare("primary", (config.primary ? config.primary->text() : "") == (config_.primary ? config_.primary->text() : ""));
  compare("store", config.store == config_.store);
  compare("listen", config.listen == config_.listen);
  compare("key_file", config.key_file == config_.key_file);
  config_.max_connections = config.max_connections;
  config_.max_environment_size = config.max_environment_size;
  config_.history = config.history;
  config_.heartbeat = config.heartbeat;
  store_->set_rules(Rules{config.history, config.max_environment_size});
  raise_file_limit(config.max_connections, log_);
  return fixed;
}

void Server::shut_down(std::function<void()> done) {
  if (shut_down_done_) return;
  loop_.cancel(port_timer_);
  loop_.cancel(room_timer_);
  watch_ports(false);
  listeners_.clear();
  replica_.reset();
  shut_down_done_ = std::move(done);
  shut_down_limit_ = loop_.now() + kShutDownTime;
  check_shut_down();
}

void Server::check_shut_down() {
  if (!shut_down_done_) return;
  loop_.cancel(shut_down_timer_);
  if (sessions_.empty()) return std::exchange(shut_down_done_, nullptr)();
  const bool over = loop_.now() >= shut_down_limit_;
  for (const auto& entry : sessions_) {
    Channel& channel = *entry.second->channel;
    if (over) {
      channel.fail(Status::unreachable, "the server stops");
    } else if (channel.idle() || !entry.second->greeted) {
      channel.finish(Status::unreachable, "the server stops");
    }
  }
  shut_down_timer_ = loop_.after(50, [this] {
    shut_down_timer_ = {};
    check_shut_down();
  });
}

}  // namespace vitefa
