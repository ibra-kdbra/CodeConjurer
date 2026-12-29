// Server and agents in one process and one thread, connected through real sockets on 127.0.0.1.
#include <fcntl.h>
#include <sys/resource.h>

#include <csignal>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

#include "core/limits.h"
#include "service_support.h"

namespace vitefa::test {
namespace {

template <class T>
T decoded(const std::pair<MessageKind, std::string>& answer) {
  T value;
  EXPECT_TRUE(decode(answer.second, value)) << "kind " << static_cast<int>(answer.first);
  return value;
}

class Service : public ::testing::Test {
 protected:
  void SetUp() override {
    std::signal(SIGPIPE, SIG_IGN);  // as the program does
    make_store(directory / "store");
    config = server_config(directory / "store");
  }
  void start() {
    server = std::make_unique<Server>(loop, config, log);
    if (port == 0) port = server->addresses().at(0).port;
    config.listen = {{"127.0.0.1", port}};
  }
  Endpoint endpoint() const { return {"127.0.0.1", port}; }
  bool until(const std::function<bool()>& condition) { return run_until(loop, condition); }

  TemporaryDirectory directory;
  ManualClock clock;
  Loop loop{clock};
  Log log{LogLevel::error, Clock::system()};
  ServerConfig config;
  std::uint16_t port = 0;
  std::unique_ptr<Server> server;
};

// ---- Login ----

TEST_F(Service, EveryRoleGetsWhatItMayAndNothingElse) {
  start();
  const std::map<std::string, Purpose> allowed = {{"admin", Purpose::administration},
                                                  {"reader", Purpose::administration},
                                                  {"agent", Purpose::agent},
                                                  {"follower", Purpose::follower}};
  for (const auto& entry : allowed) {
    for (const Purpose purpose : {Purpose::administration, Purpose::agent, Purpose::follower}) {
      Peer peer(loop, endpoint(), entry.first, purpose);
      EXPECT_EQ(peer.connect(), purpose == entry.second) << entry.first << " " << static_cast<int>(purpose);
      if (purpose != entry.second) {
        EXPECT_EQ(peer.close_status, Status::denied);
        EXPECT_NE(peer.close_reason.find("no permission"), std::string::npos) << peer.close_reason;
      }
    }
  }
}

TEST_F(Service, WrongAndUnknownKeysGetTheSameAnswer) {
  start();
  KeyFile wrong = key_of("admin");
  wrong.secret[5] ^= 1;
  KeyFile longer = key_of("admin");
  longer.secret += "x";
  std::string reason;
  for (const KeyFile& key : {wrong, longer, key_of("nobody"), KeyFile{"x", std::string(64, 'a')}}) {
    Peer peer(loop, endpoint(), key, Purpose::administration);
    EXPECT_FALSE(peer.connect());
    EXPECT_EQ(peer.close_status, Status::denied);
    std::string text = peer.close_reason;
    if (const auto at = text.find("'" + key.name + "'"); at != std::string::npos) text.replace(at, key.name.size() + 2, "KEY");
    if (reason.empty()) reason = text;
    EXPECT_EQ(text, reason);
  }
}

TEST_F(Service, ReadersCanOnlyRead) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "test"));
  ASSERT_EQ(admin.set("a", "1"), 1U);
  ASSERT_EQ(admin.set("a", "2", "test"), 1U);

  Peer reader(loop, endpoint(), "reader", Purpose::administration);
  ASSERT_TRUE(reader.connect());
  const NameRequest shop_a{"shop", "a", false};
  ChangeRequest change;
  change.environment = "shop";
  change.edits.push_back({"a", false, ValueType::string, "9", std::nullopt});
  const auto denied = [&](const std::pair<MessageKind, std::string>& answer) {
    return answer.first == MessageKind::failure && decoded<Refusal>(answer).status == Status::denied;
  };
  EXPECT_TRUE(denied(reader.ask(MessageKind::change, change)));
  EXPECT_TRUE(denied(reader.ask(MessageKind::add_environment, NameRequest{"x", "", false})));
  EXPECT_TRUE(denied(reader.ask(MessageKind::remove_environment, NameRequest{"shop", "", true})));
  EXPECT_TRUE(denied(reader.ask(MessageKind::rollback, RollbackRequest{"shop", 0, ""})));
  EXPECT_TRUE(denied(reader.ask(MessageKind::add_key, Key{"evil", Role::admin, {}, secret_of("evil"), 0})));
  EXPECT_TRUE(denied(reader.ask(MessageKind::remove_key, NameRequest{"", "admin", false})));
  EXPECT_TRUE(denied(reader.ask(MessageKind::list_keys, NameRequest{})));
  EXPECT_EQ(decoded<SettingList>(reader.ask(MessageKind::get, shop_a)).settings.at(0).value, "1");

  // Limited to one environment: the others are not even listed.
  Peer limited(loop, endpoint(), "reader1", Purpose::administration);
  ASSERT_TRUE(limited.connect());
  EXPECT_EQ(decoded<EnvironmentList>(limited.ask(MessageKind::list_environments, NameRequest{})).names, std::vector<std::string>{"shop"});
  EXPECT_EQ(decoded<ServerStatus>(limited.ask(MessageKind::status, NameRequest{})).environments.size(), 1U);
  EXPECT_EQ(limited.ask(MessageKind::get, shop_a).first, MessageKind::settings);
  for (const char* name : {"test", "nothing"}) {  // the answer does not tell which of them exists
    const NameRequest request{name, "a", false};
    EXPECT_TRUE(denied(limited.ask(MessageKind::get, request)));
    EXPECT_TRUE(denied(limited.ask(MessageKind::show_environment, request)));
    EXPECT_TRUE(denied(limited.ask(MessageKind::list_agents, request)));
    EXPECT_TRUE(denied(limited.ask(MessageKind::watch, request)));
    EXPECT_TRUE(denied(limited.ask(MessageKind::list, ListRequest{name, "", 0, false})));
    EXPECT_TRUE(denied(limited.ask(MessageKind::history, HistoryRequest{name, "", 0})));
    change.environment = name;
    change.only_show = true;
    EXPECT_TRUE(denied(limited.ask(MessageKind::change, change)));
  }
  EXPECT_EQ(admin.set("b", "still works"), 2U);
}

TEST_F(Service, KeyListHasNoSecrets) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  const auto answer = admin.ask(MessageKind::list_keys, NameRequest{});
  EXPECT_EQ(decoded<KeyList>(answer).keys.size(), 6U);
  EXPECT_EQ(answer.second.find("####"), std::string::npos);
}

Fd raw_connection(const Endpoint& endpoint) {
  Fd socket(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(endpoint.port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  EXPECT_EQ(::connect(socket.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address), 0);
  return socket;
}

bool is_closed(const Fd& socket) {
  char byte = 0;
  while (true) {
    const ssize_t count = ::recv(socket.get(), &byte, 1, MSG_DONTWAIT);
    if (count > 0) continue;  // a TLS alert
    return count == 0 || (errno != EAGAIN && errno != EWOULDBLOCK);
  }
}

TEST_F(Service, DeletedKeyEndsItsConnections) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  Peer reader(loop, endpoint(), "reader", Purpose::administration);
  ASSERT_TRUE(reader.connect());
  Agent agent(loop, agent_config(directory, "a", {endpoint()}), log);
  ASSERT_TRUE(until([&] { return agent.connected() && agent.position().identity.sequence != 0; }));
  EXPECT_EQ(admin.ask(MessageKind::remove_key, NameRequest{"", "reader", false}).first, MessageKind::done);
  EXPECT_TRUE(until([&] { return reader.closed; }));
  EXPECT_EQ(reader.close_status, Status::denied);
  EXPECT_EQ(admin.ask(MessageKind::remove_key, NameRequest{"", "agent", false}).first, MessageKind::done);
  EXPECT_TRUE(until([&] { return !agent.connected(); }));
  Peer again(loop, endpoint(), "reader", Purpose::administration);
  EXPECT_FALSE(again.connect());
  EXPECT_FALSE(admin.closed);
  // The key in use and the last administrator are protected.
  EXPECT_EQ(admin.ask(MessageKind::remove_key, NameRequest{"", "admin", false}).first, MessageKind::failure);
}

// The proof was made with the old key, the greeting comes when there is a new one with the same name.
TEST_F(Service, ReplacedKeyDuringTheLogin) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  Fd socket = raw_connection(endpoint());
  ASSERT_EQ(::fcntl(socket.get(), F_SETFL, O_NONBLOCK), 0);
  const auto channel = Channel::create(loop, std::move(socket), TlsContext::client("reader", secret_of("reader")), false);
  bool ready = false;
  bool welcome = false;
  bool closed = false;
  Channel::Events events;
  events.ready = [&] { ready = true; };
  events.message = [&](MessageKind kind, const std::string&) { welcome = kind == MessageKind::welcome; };
  events.closed = [&](Status, const std::string&) { closed = true; };
  channel->start(std::move(events));
  ASSERT_TRUE(until([&] { return ready; }));
  ASSERT_EQ(admin.ask(MessageKind::remove_key, NameRequest{"", "reader", false}).first, MessageKind::done);
  ASSERT_EQ(admin.ask(MessageKind::add_key, Key{"reader", Role::reader, {}, secret_of("another"), 0}).first, MessageKind::done);
  channel->send(MessageKind::hello, Hello{kProtocolVersion, Purpose::administration});
  EXPECT_TRUE(until([&] { return closed || welcome; }));
  EXPECT_FALSE(welcome);
  channel->set_events({});
}

// Bytes of an earlier connection prove nothing.
TEST_F(Service, RecordedConnectionIsRefused) {
  start();
  std::string recorded;
  {
    Proxy proxy(loop, port, [&](Proxy::Link&, std::string& bytes, bool from_server) {
      if (!from_server) recorded += bytes;
      return true;
    });
    Peer admin(loop, proxy.endpoint(), "admin", Purpose::administration);
    ASSERT_TRUE(admin.connect());
    ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  }
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::remove_environment, "shop"));
  const Fd again = raw_connection(endpoint());
  ASSERT_EQ(::send(again.get(), recorded.data(), recorded.size(), MSG_NOSIGNAL), static_cast<ssize_t>(recorded.size()));
  EXPECT_TRUE(until([&] { return is_closed(again); }));
  EXPECT_EQ(server->store().data().find("shop"), nullptr);
}

// ---- Foreign and damaged input ----

TEST_F(Service, ForeignProtocolsAreThrownOut) {
  start();
  std::mt19937 random(5);
  std::vector<std::string> inputs = {"GET / HTTP/1.0\r\n\r\n", std::string(20000, '\0'), std::string("\x16\x03\x01\xff\xff", 5) + std::string(70000, 'x')};
  std::string noise(5000, ' ');
  for (char& c : noise) c = static_cast<char>(random());
  inputs.push_back(noise);
  for (const std::string& input : inputs) {
    const Fd socket = raw_connection(endpoint());
    ::send(socket.get(), input.data(), input.size(), MSG_NOSIGNAL);
    EXPECT_TRUE(until([&] { return is_closed(socket); }));
  }
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  EXPECT_TRUE(admin.connect());
}

// An opened and encrypted connection without the greeting that a Dialer sends.
struct RawPeer {
  RawPeer(Loop& loop, const Endpoint& endpoint, const std::string& name) {
    Fd socket = raw_connection(endpoint);
    ::fcntl(socket.get(), F_SETFL, O_NONBLOCK);
    channel = Channel::create(loop, std::move(socket), TlsContext::client(name, secret_of(name)), false);
    Channel::Events events;
    events.ready = [this] { ready = true; };
    events.message = [this](MessageKind kind, const std::string&) { last = kind; };
    events.closed = [this](Status, const std::string& reason) {
      closed = true;
      close_reason = reason;
    };
    channel->start(std::move(events));
  }
  ~RawPeer() { channel->set_events({}); }
  std::shared_ptr<Channel> channel;
  bool ready = false;
  bool closed = false;
  std::string close_reason;
  MessageKind last = MessageKind::alive;
};

TEST_F(Service, GreetingComesFirstAndMustFit) {
  start();
  {
    RawPeer peer(loop, endpoint(), "admin");
    ASSERT_TRUE(until([&] { return peer.ready; }));
    peer.channel->send(MessageKind::add_environment, NameRequest{"shop", "", false});
    EXPECT_TRUE(until([&] { return peer.closed; }));
    EXPECT_NE(peer.close_reason.find("greeting"), std::string::npos) << peer.close_reason;
  }
  {
    RawPeer peer(loop, endpoint(), "admin");
    ASSERT_TRUE(until([&] { return peer.ready; }));
    peer.channel->send(MessageKind::hello, Hello{99, Purpose::administration});
    EXPECT_TRUE(until([&] { return peer.closed; }));
    EXPECT_EQ(peer.close_reason, "this server speaks version 1 of the protocol, not 99");
  }
  {
    RawPeer peer(loop, endpoint(), "admin");
    ASSERT_TRUE(until([&] { return peer.ready; }));
    peer.channel->send_bytes(MessageKind::hello, std::string(100000, 'x'));
    EXPECT_TRUE(until([&] { return peer.closed; }));
  }
  EXPECT_TRUE(server->store().data().environments().empty());
}

TEST_F(Service, DamagedMessagesNeverHarmTheServer) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  ASSERT_EQ(admin.set("a", "1"), 1U);
  const std::uint64_t before = server->store().data().info().sequence;
  std::mt19937 random(11);
  for (int kind = 1; kind < enum_count(MessageKind{}); ++kind) {
    for (const std::string name : {"admin", "agent", "follower"}) {
      Peer peer(loop, endpoint(), name,
                name == "admin" ? Purpose::administration : name == "agent" ? Purpose::agent : Purpose::follower);
      ASSERT_TRUE(peer.connect());
      std::string bytes(random() % 60, '\0');
      for (char& c : bytes) c = static_cast<char>(random() % 3 == 0 ? random() : 0xff);
      peer.channel->send_bytes(static_cast<MessageKind>(kind), bytes);
      EXPECT_TRUE(until([&] { return peer.closed; })) << kind << " " << name;
    }
  }
  EXPECT_EQ(server->store().data().info().sequence, before);
  EXPECT_EQ(admin.set("a", "2"), 2U);
}

TEST_F(Service, RequestsAreCheckedByTheServerToo) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  EXPECT_EQ(admin.ask(MessageKind::add_environment, NameRequest{"../etc", "", false}).first, MessageKind::failure);
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  EXPECT_EQ(admin.set("", "x"), 0U);
  EXPECT_EQ(admin.set("a\nb", "x"), 0U);
  EXPECT_EQ(admin.set(" a", "x"), 0U);
  EXPECT_EQ(admin.set(std::string(kMaxSettingName + 1, 'n'), "x"), 0U);
  EXPECT_EQ(admin.set("a", "\xff"), 0U);
  EXPECT_EQ(admin.set("a", std::string("\0", 1)), 0U);
  EXPECT_EQ(admin.set("a", std::string(kMaxValue + 1, 'v')), 0U);
  ChangeRequest json;
  json.environment = "shop";
  json.edits.push_back({"a", false, ValueType::json, "{", std::nullopt});
  EXPECT_EQ(decoded<Refusal>(admin.ask(MessageKind::change, json)).status, Status::usage);
  EXPECT_EQ(admin.ask(MessageKind::add_key, Key{"weak", Role::admin, {}, "short", 0}).first, MessageKind::failure);
  EXPECT_EQ(admin.set("a", std::string(kMaxValue, 'v')), 1U);
  EXPECT_FALSE(admin.closed);
}

// ---- Time ----

TEST_F(Service, LoginMustBeQuick) {
  start();
  const Fd silent = raw_connection(endpoint());
  RawPeer half(loop, endpoint(), "admin");  // the encryption is there, but no greeting follows
  ASSERT_TRUE(until([&] { return half.ready; }));
  clock.advance(Channel::kLoginTime - 1000);
  for (int i = 0; i < 20; ++i) loop.run_once(1);
  EXPECT_FALSE(is_closed(silent));
  for (int i = 0; i < 4; ++i) {
    clock.advance(1000);
    for (int j = 0; j < 5; ++j) loop.run_once(1);
  }
  EXPECT_TRUE(until([&] { return is_closed(silent) && half.closed; }));
}

TEST_F(Service, SilentPeersAreNoticedAndLivingOnesStay) {
  config.heartbeat = 1000;
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  // The proxy lets everything pass until it is told to swallow it, like a cable that was pulled out.
  bool swallow = false;
  Proxy proxy(loop, port, [&](Proxy::Link&, std::string& bytes, bool) {
    if (swallow) bytes.clear();
    return true;
  });
  Agent near(loop, agent_config(directory, "near", {endpoint()}), log);
  Agent far(loop, agent_config(directory, "far", {proxy.endpoint()}), log);
  ASSERT_TRUE(until([&] { return near.position().identity.sequence != 0 && far.position().identity.sequence != 0; }));
  const auto pass = [&](int milliseconds) {
    for (int i = 0; i < milliseconds; i += 100) {
      clock.advance(100);
      for (int j = 0; j < 6; ++j) loop.run_once(1);
    }
  };
  pass(10000);
  EXPECT_TRUE(near.connected());
  EXPECT_TRUE(far.connected());
  EXPECT_FALSE(admin.closed);
  swallow = true;
  pass(2500);
  EXPECT_TRUE(far.connected());
  pass(1500);
  EXPECT_FALSE(far.connected());
  EXPECT_TRUE(near.connected());
  const auto agents = decoded<AgentList>(admin.ask(MessageKind::list_agents, NameRequest{}));
  ASSERT_EQ(agents.agents.size(), 1U);  // the server has noticed it, too
  EXPECT_EQ(agents.agents[0].name, "near");
  swallow = false;
  proxy.cut_all();
  pass(8000);
  EXPECT_TRUE(far.connected());
}

TEST_F(Service, ConnectionsAreLimited) {
  config.max_connections = 3;
  start();
  std::vector<std::unique_ptr<Peer>> peers;
  for (int i = 0; i < 3; ++i) {
    peers.push_back(std::make_unique<Peer>(loop, endpoint(), "admin", Purpose::administration));
    ASSERT_TRUE(peers.back()->connect());
  }
  Peer extra(loop, endpoint(), "admin", Purpose::administration);
  EXPECT_FALSE(extra.connect());
  EXPECT_EQ(extra.close_status, Status::unreachable);
  peers.pop_back();
  EXPECT_TRUE(until([&] {
    Peer next(loop, endpoint(), "admin", Purpose::administration);
    return next.connect();
  }));
}

TEST_F(Service, StrangersKeepNobodyOut) {
  config.max_connections = 3;
  start();
  std::vector<Fd> silent;
  const auto strangers = [&](int count) {
    for (int i = 0; i < count; ++i) {
      silent.push_back(raw_connection(endpoint()));
      loop.run_once(0);
    }
  };
  // More than the allowed connections, none with a key.
  strangers(10);
  std::vector<std::unique_ptr<Peer>> peers;
  for (int i = 0; i < 3; ++i) {
    peers.push_back(std::make_unique<Peer>(loop, endpoint(), "admin", Purpose::administration));
    ASSERT_TRUE(peers.back()->connect()) << i;
  }
  peers.pop_back();
  // More than can wait for a login. The first ones have to go as soon as they have had enough time.
  strangers(520);
  clock.advance(600);
  EXPECT_TRUE(until([&] {
    Peer next(loop, endpoint(), "admin", Purpose::administration);
    return next.connect();
  }));
  EXPECT_TRUE(is_closed(silent.front()));
  EXPECT_FALSE(peers.front()->closed);
}

TEST_F(Service, ReadersCanCompareLargeDocuments) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  Peer reader(loop, endpoint(), "reader", Purpose::administration);
  ASSERT_TRUE(reader.connect());
  ChangeRequest change;
  change.environment = "shop";
  change.only_show = true;
  for (int i = 0; i < 300; ++i) change.edits.push_back({"a" + std::to_string(i), false, ValueType::string, std::string(5000, 'x'), std::nullopt});
  EXPECT_EQ(reader.ask(MessageKind::change, change).first, admin.ask(MessageKind::change, change).first);
  EXPECT_FALSE(reader.closed);
  // Nothing else that a reader can ask is long.
  EXPECT_EQ(decoded<Refusal>(reader.ask(MessageKind::list, ListRequest{"shop", std::string(2000, 'a'), 0, false})).status, Status::refused);
  reader.channel->send(MessageKind::list, ListRequest{"shop", std::string(100000, 'a'), 0, false});
  EXPECT_TRUE(until([&] { return reader.closed; }));
}

// ---- Agents ----

TEST_F(Service, AgentGetsStateAndChanges) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  const AgentConfig agent_settings = agent_config(directory, "a", {endpoint()});
  const std::string& shm = agent_settings.shm_file;
  Agent agent(loop, agent_settings, log);
  // The environment does not exist yet. The agent waits and shows an empty state.
  ASSERT_TRUE(until([&] { return agent.connected(); }));
  EXPECT_EQ(published_value(shm, "x"), "(missing)");
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  ASSERT_EQ(admin.set("x", "1"), 1U);
  EXPECT_TRUE(until([&] { return published_value(shm, "x") == "1"; }));
  ASSERT_EQ(admin.set("x", ""), 2U);
  EXPECT_TRUE(until([&] { return published_value(shm, "x").empty(); }));
  ChangeRequest removal;
  removal.environment = "shop";
  removal.edits.push_back({"x", true, ValueType::string, "", std::nullopt});
  removal.edits.push_back({"y", false, ValueType::list, "[1]", std::nullopt});
  ASSERT_EQ(admin.ask(MessageKind::change, removal).first, MessageKind::done);
  EXPECT_TRUE(until([&] { return published_value(shm, "y") == "[1]"; }));
  EXPECT_EQ(published_value(shm, "x"), "(missing)");
  ASSERT_TRUE(until([&] {
    const auto list = decoded<AgentList>(admin.ask(MessageKind::list_agents, NameRequest{"shop", "", false}));
    return list.agents.size() == 1 && list.agents[0].revision == 3 && !list.agents[0].behind && list.agents[0].state == AgentState::ok;
  }));

  // Deleted and created again: the revisions start again, and nothing of the old one remains.
  ASSERT_TRUE(admin.environment(MessageKind::remove_environment, "shop"));
  EXPECT_TRUE(until([&] { return published_value(shm, "y") == "(missing)"; }));
  EXPECT_EQ(agent.position().identity.sequence, 0U);
  EXPECT_TRUE(agent.connected());
  EXPECT_EQ(decoded<AgentList>(admin.ask(MessageKind::list_agents, NameRequest{})).agents.at(0).state, AgentState::no_environment);
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  ASSERT_EQ(admin.set("z", "new"), 1U);
  EXPECT_TRUE(until([&] { return published_value(shm, "z") == "new"; }));
}

TEST_F(Service, EnvironmentReplacedWhileTheAgentIsAway) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  for (int i = 1; i <= 5; ++i) ASSERT_EQ(admin.set("old" + std::to_string(i), "x"), static_cast<std::uint64_t>(i));
  const AgentConfig agent_settings = agent_config(directory, "a", {endpoint()});
  {
    Agent agent(loop, agent_settings, log);
    ASSERT_TRUE(until([&] { return agent.position().revision == 5; }));
  }
  ASSERT_TRUE(admin.environment(MessageKind::remove_environment, "shop"));
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  for (int i = 1; i <= 5; ++i) ASSERT_EQ(admin.set("new" + std::to_string(i), "y"), static_cast<std::uint64_t>(i));
  Agent agent(loop, agent_settings, log);
  EXPECT_EQ(published_value(agent_settings.shm_file, "old1"), "x");  // the last known state, until the server is there
  EXPECT_TRUE(until([&] { return published_value(agent_settings.shm_file, "new5") == "y"; }));
  EXPECT_EQ(published_value(agent_settings.shm_file, "old1"), "(missing)");
}

TEST_F(Service, KnownStateIsThereWithoutServer) {
  start();
  AgentConfig agent_settings = agent_config(directory, "a", {endpoint()});
  {
    Peer admin(loop, endpoint(), "admin", Purpose::administration);
    ASSERT_TRUE(admin.connect());
    ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
    ASSERT_EQ(admin.set("x", "kept"), 1U);
    Agent agent(loop, agent_settings, log);
    ASSERT_TRUE(until([&] { return agent.position().revision == 1; }));
  }
  server.reset();
  {
    Agent agent(loop, agent_settings, log);  // from the shared memory
    EXPECT_EQ(published_value(agent_settings.shm_file, "x"), "kept");
  }
  std::filesystem::remove(agent_settings.shm_file);
  {
    Agent agent(loop, agent_settings, log);  // from the cache file, as after a restart of the machine
    EXPECT_EQ(published_value(agent_settings.shm_file, "x"), "kept");
  }
  // One flipped bit in the cache: it must not be used.
  std::filesystem::remove(agent_settings.shm_file);
  std::string cache = read_text(agent_settings.cache_file);
  const std::size_t at = cache.rfind("kept");
  ASSERT_NE(at, std::string::npos);
  cache[at] ^= 1;
  write_text(agent_settings.cache_file, cache);
  {
    Agent agent(loop, agent_settings, log);
    EXPECT_EQ(published_value(agent_settings.shm_file, "x"), "(missing)");
    start();
    EXPECT_TRUE(until([&] {
      clock.advance(50);
      return published_value(agent_settings.shm_file, "x") == "kept";
    }));
  }
  // The cache of another environment is of no use.
  agent_settings.environment = "other";
  Agent agent(loop, agent_settings, log);
  EXPECT_EQ(published_value(agent_settings.shm_file, "x", "other"), "(missing)");
}

// All file descriptors are used up. That is a reason to try again later and not to end.
TEST_F(Service, NoFileDescriptorLeft) {
  start();
  const AgentConfig settings = agent_config(directory, "a", {endpoint()});
  Agent agent(loop, settings, log);
  ASSERT_TRUE(until([&] { return agent.connected(); }));
  server.reset();
  ASSERT_TRUE(until([&] { return !agent.connected(); }));
  rlimit usual{};
  ASSERT_EQ(::getrlimit(RLIMIT_NOFILE, &usual), 0);
  rlimit low = usual;
  low.rlim_cur = 100;
  ASSERT_EQ(::setrlimit(RLIMIT_NOFILE, &low), 0);
  std::vector<Fd> files;
  while (true) {
    Fd file(::open("/dev/null", O_RDONLY | O_CLOEXEC));
    if (!file) break;
    files.push_back(std::move(file));
  }
  ASSERT_EQ(errno, EMFILE);
  for (int i = 0; i < 50; ++i) {
    clock.advance(1000);
    ASSERT_NO_THROW(loop.run_once(1));
  }
  files.clear();
  ASSERT_EQ(::setrlimit(RLIMIT_NOFILE, &usual), 0);
  start();
  EXPECT_TRUE(until([&] {
    clock.advance(100);
    return agent.connected();
  }));
}

// The disk was full for a while. The last state gets into the cache file afterwards, also if nothing changes any more.
TEST_F(Service, CacheFileIsWrittenLater) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  const AgentConfig settings = agent_config(directory, "a", {endpoint()});
  Agent agent(loop, settings, log);
  ASSERT_TRUE(until([&] { return agent.position().identity.sequence != 0; }));
  for (const char* end : {"~new", ".new"}) std::filesystem::create_directories(settings.cache_file + end + "/in the way");
  ASSERT_EQ(admin.set("x", "1"), 1U);
  ASSERT_TRUE(until([&] { return agent.position().revision == 1; }));
  for (int i = 0; i < 5; ++i) {
    clock.advance(1000);
    loop.run_once(1);
  }
  EXPECT_EQ(published_value(settings.cache_file, "x"), "(missing)");
  for (const char* end : {"~new", ".new"}) std::filesystem::remove_all(settings.cache_file + end);
  EXPECT_TRUE(until([&] {
    clock.advance(1000);
    return published_value(settings.cache_file, "x") == "1";
  }));
}

// A night without any server, with many attempts in between.
TEST_F(Service, AgentComesBackAfterManyHours) {
  start();
  const AgentConfig settings = agent_config(directory, "a", {endpoint()});
  Agent agent(loop, settings, log);
  {
    Peer admin(loop, endpoint(), "admin", Purpose::administration);
    ASSERT_TRUE(admin.connect());
    ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
    ASSERT_EQ(admin.set("x", "before"), 1U);
    ASSERT_TRUE(until([&] { return agent.position().revision == 1; }));
  }
  server.reset();
  const std::size_t files = static_cast<std::size_t>(std::distance(std::filesystem::directory_iterator("/proc/self/fd"), {}));
  for (int second = 0; second < 10 * 3600; second += 10) {
    clock.advance(10000);
    loop.run_once(0);
  }
  EXPECT_EQ(published_value(settings.shm_file, "x"), "before");
  EXPECT_LE(static_cast<std::size_t>(std::distance(std::filesystem::directory_iterator("/proc/self/fd"), {})), files + 2);
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_EQ(admin.set("x", "after"), 2U);
  std::int64_t waited = 0;
  EXPECT_TRUE(until([&] {
    clock.advance(100);
    waited += 100;
    return published_value(settings.shm_file, "x") == "after";
  }));
  EXPECT_LE(waited, 60000);
}

// Hundreds of requests in one packet from somebody who reads no answer: only a few answers are made before he reads.
TEST_F(Service, RequestsWaitUntilAnswersAreRead) {
  int pair[2];
  ASSERT_EQ(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, pair), 0);
  const auto find = [](const std::string& name) -> std::optional<std::string> { return secret_of(name); };
  const auto answering = Channel::create(loop, Fd(pair[0]), TlsContext::server(find), true);
  int handled = 0;
  Channel::Events events;
  events.message = [&](MessageKind, const std::string& content) {
    ASSERT_EQ(content, std::to_string(handled));  // in the right order
    ++handled;
    answering->send_bytes(MessageKind::settings, std::string(1 << 20, 'v'));
  };
  answering->start(std::move(events));
  answering->set_max_message(100);
  // The TLS side of the other end is driven by hand, so that nothing is read.
  TlsStream asking(TlsContext::client("x", secret_of("x")), pair[1], false);
  const Fd other(pair[1]);
  ASSERT_TRUE(until([&] { return asking.handshake() == TlsStream::Result::done; }));
  std::string requests;
  constexpr int kRequests = 300;
  for (int i = 0; i < kRequests; ++i) {
    const std::string content = std::to_string(i);
    requests += frame_header(MessageKind::get, false, content.size()) + content;
  }
  std::size_t count = 0;
  ASSERT_EQ(asking.write(requests, count), TlsStream::Result::done);
  ASSERT_EQ(count, requests.size());
  for (int i = 0; i < 200; ++i) loop.run_once(1);
  EXPECT_GT(handled, 0);
  EXPECT_LT(handled, 40);
  // As soon as he reads, all of them get their answer.
  std::uint64_t received = 0;
  std::vector<char> buffer(1 << 16);
  EXPECT_TRUE(until([&] {
    while (asking.read(buffer.data(), buffer.size(), count) == TlsStream::Result::done) received += count;
    return received >= std::uint64_t{kRequests} << 20;
  }));
  EXPECT_EQ(handled, kRequests);
  answering->set_events({});
}

TEST_F(Service, AgentRefusesWhatItCanNotUse) {
  start();
  AgentConfig settings = agent_config(directory, "a", {endpoint()});
  const auto refusal = [&](const AgentConfig& config_to_try) -> std::string {
    try {
      const Agent agent(loop, config_to_try, log);
    } catch (const Error& error) {
      return error.what();
    }
    return "(accepted)";
  };
  write_text(settings.shm_file, "somebody else's data");
  EXPECT_NE(refusal(settings).find("not a file of a vitefa agent"), std::string::npos);
  EXPECT_EQ(read_text(settings.shm_file), "somebody else's data");
  std::filesystem::remove(settings.shm_file);
  EXPECT_EQ(refusal(settings), "(accepted)");
  {
    const Agent first(loop, settings, log);
    EXPECT_NE(refusal(settings).find("in use by another agent"), std::string::npos);
  }
  AgentConfig bad = settings;
  bad.shm_file = directory / "missing/file";
  EXPECT_NE(refusal(bad).find("missing/file"), std::string::npos);
  bad = settings;
  bad.cache_file = directory / "missing/file";
  EXPECT_NE(refusal(bad).find("missing/file"), std::string::npos);
  // Two agents with different cache files, but the same shared memory.
  {
    const Agent first(loop, settings, log);
    bad = settings;
    bad.cache_file = directory / "other.cache";
    EXPECT_NE(refusal(bad).find("a.shm' is in use by another agent"), std::string::npos);
  }
  // Nothing that belongs to somebody else is replaced.
  bad = settings;
  bad.cache_file = directory / "device";
  ASSERT_EQ(::symlink("/dev/null", bad.cache_file.c_str()), 0);
  EXPECT_NE(refusal(bad).find("device"), std::string::npos);
  bad.cache_file = directory / "letter";
  write_text(bad.cache_file, "Dear Sir or Madam");
  EXPECT_NE(refusal(bad).find("it is not touched"), std::string::npos);
  EXPECT_EQ(read_text(bad.cache_file), "Dear Sir or Madam");
  write_text(bad.cache_file, "");  // left behind by a machine that lost power
  EXPECT_EQ(refusal(bad), "(accepted)");
  bad = settings;
  bad.key_file = directory / "nokey";
  EXPECT_NE(refusal(bad).find("nokey"), std::string::npos);
  bad = settings;
  bad.on_change = directory / "noprogram";
  EXPECT_NE(refusal(bad).find("noprogram"), std::string::npos);
  bad = settings;
  bad.shm_group = "no-such-group-here";
  EXPECT_NE(refusal(bad).find("no-such-group-here"), std::string::npos);
  ::chmod(settings.key_file.c_str(), 0644);
  EXPECT_NE(refusal(settings).find("agent.key"), std::string::npos);
}

TEST_F(Service, TooLittleSharedMemoryKeepsTheLastState) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  AgentConfig agent_settings = agent_config(directory, "a", {endpoint()});
  agent_settings.shm_size = 1000;
  Agent agent(loop, agent_settings, log);
  ASSERT_EQ(admin.set("a", std::string(999, 'a')), 1U);  // exactly 1000 bytes with its name
  ASSERT_TRUE(until([&] { return published_value(agent_settings.shm_file, "a").size() == 999; }));
  ASSERT_EQ(admin.set("b", "b"), 2U);
  AgentLine line;
  ASSERT_TRUE(until([&] {
    const auto list = decoded<AgentList>(admin.ask(MessageKind::list_agents, NameRequest{}));
    if (list.agents.size() != 1) return false;
    line = list.agents[0];
    return line.state == AgentState::too_small;
  }));
  EXPECT_EQ(line.revision, 1U);  // what programs see there
  EXPECT_TRUE(line.behind);
  EXPECT_EQ(published_value(agent_settings.shm_file, "b"), "(missing)");
  ASSERT_EQ(admin.set("a", "short"), 3U);
  EXPECT_TRUE(until([&] { return published_value(agent_settings.shm_file, "b") == "b"; }));
  EXPECT_EQ(published_value(agent_settings.shm_file, "a"), "short");

  // More room after the configuration was read again.
  ASSERT_EQ(admin.set("a", std::string(5000, 'c')), 4U);
  ASSERT_TRUE(until([&] { return agent.position().revision == 4; }));
  EXPECT_EQ(published_value(agent_settings.shm_file, "a"), "short");
  agent_settings.shm_size = 10000;
  EXPECT_TRUE(agent.reconfigure(agent_settings).empty());
  EXPECT_EQ(published_value(agent_settings.shm_file, "a").size(), 5000U);
}

TEST_F(Service, ReconfigureNamesWhatNeedsANewStart) {
  start();
  AgentConfig agent_settings = agent_config(directory, "a", {endpoint()});
  Agent agent(loop, agent_settings, log);
  agent_settings.environment = "other";
  agent_settings.shm_file = directory / "other";
  EXPECT_EQ(agent.reconfigure(agent_settings), (std::vector<std::string>{"environment", "shm_file"}));
  ServerConfig changed = config;
  changed.listen = {{"127.0.0.1", 1}};
  changed.max_connections = 7;
  EXPECT_EQ(server->reconfigure(changed), std::vector<std::string>{"listen"});
}

TEST_F(Service, MissedChangesArriveAsDifferenceOrCompletely) {
  config.history = 10;
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  ASSERT_EQ(admin.set("big", std::string(100000, 'b')), 1U);
  const AgentConfig agent_settings = agent_config(directory, "a", {endpoint()});
  { 
    Agent agent(loop, agent_settings, log);
    ASSERT_TRUE(until([&] { return agent.position().revision == 1; }));
  }
  std::uint64_t received = 0;
  Proxy proxy(loop, port, [&](Proxy::Link&, std::string& bytes, bool from_server) {
    if (from_server) received += bytes.size();
    return true;
  });
  AgentConfig behind_proxy = agent_settings;
  behind_proxy.servers = {proxy.endpoint()};
  for (std::uint64_t i = 2; i <= 6; ++i) ASSERT_EQ(admin.set("small", std::to_string(i)), i);
  {
    Agent agent(loop, behind_proxy, log);
    ASSERT_TRUE(until([&] { return agent.position().revision == 6; }));
    EXPECT_LT(received, 5000U);  // the big value did not travel again
  }
  for (std::uint64_t i = 7; i <= 30; ++i) ASSERT_EQ(admin.set("small", std::to_string(i)), i);
  received = 0;
  Agent agent(loop, behind_proxy, log);
  ASSERT_TRUE(until([&] { return agent.position().revision == 30; }));
  EXPECT_GT(received, 100000U);  // older than the kept history
  EXPECT_EQ(published_value(agent_settings.shm_file, "small"), "30");
}

TEST_F(Service, CutConnectionsNeverLeaveHalfAState) {
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  // Two settings that always change together; a mixture would show different numbers.
  const auto set_pair = [&](int number) {
    ChangeRequest request;
    request.environment = "shop";
    const std::string text(20000, static_cast<char>('a' + number % 26));
    request.edits.push_back({"first", false, ValueType::string, std::to_string(number) + text, std::nullopt});
    request.edits.push_back({"second", false, ValueType::string, std::to_string(number) + text, std::nullopt});
    return admin.ask(MessageKind::change, request).first == MessageKind::done;
  };
  ASSERT_TRUE(set_pair(0));
  std::uint64_t budget = 1;
  Proxy proxy(loop, port, [&](Proxy::Link& link, std::string& bytes, bool from_server) {
    if (!from_server || link.to_client + bytes.size() <= budget) return true;
    bytes.resize(budget - std::min(budget, link.to_client));
    return false;
  });
  const AgentConfig agent_settings = agent_config(directory, "a", {proxy.endpoint()});
  Agent agent(loop, agent_settings, log);
  std::mt19937 random(3);
  int seen = 0;
  for (int number = 1; number <= 100; ++number) {
    ASSERT_TRUE(set_pair(number));
    budget = 1 + random() % 60000;
    if (number == 100) budget = UINT64_MAX;
    const bool complete = until([&] {
      clock.advance(500);
      const std::string first = published_value(agent_settings.shm_file, "first");
      EXPECT_EQ(first, published_value(agent_settings.shm_file, "second"));
      return agent.position().revision == static_cast<std::uint64_t>(number) + 1 || (number < 100 && random() % 40 == 0);
    });
    ASSERT_TRUE(complete);
    if (agent.position().revision == static_cast<std::uint64_t>(number) + 1) ++seen;
  }
  EXPECT_EQ(agent.position().revision, 101U);
  EXPECT_GT(seen, 5);
  EXPECT_GT(proxy.links().size(), 50U);
}

TEST_F(Service, FiftyAgentsAlwaysArriveAtTheSameState) {
  config.history = 40;
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  std::mt19937 random(2024);
  Proxy proxy(loop, port, [&](Proxy::Link&, std::string&, bool) { return random() % 400 != 0; });
  std::vector<std::unique_ptr<Agent>> agents;
  for (int i = 0; i < 50; ++i) {
    agents.push_back(std::make_unique<Agent>(loop, agent_config(directory, "a" + std::to_string(i), {proxy.endpoint()}), log));
  }
  std::map<std::string, std::string> expected;  // an independent model
  for (int step = 0; step < 2000; ++step) {
    ChangeRequest request;
    request.environment = "shop";
    std::map<std::string, std::string> next = expected;
    std::set<std::string> used;
    for (std::uint32_t i = 0; i <= random() % 3; ++i) {
      const std::string name = "n" + std::to_string(random() % 30);
      if (!used.insert(name).second) continue;
      if (random() % 4 == 0 && next.count(name) != 0) {
        request.edits.push_back({name, true, ValueType::string, "", std::nullopt});
        next.erase(name);
      } else {
        const std::string value = std::to_string(random()) + std::string(random() % 40, 'v');
        request.edits.push_back({name, false, ValueType::string, value, std::nullopt});
        next[name] = value;
      }
    }
    admin.channel->send(MessageKind::change, request);
    ASSERT_EQ(admin.receive().first, MessageKind::done);
    expected = next;
    clock.advance(10);
  }
  const std::uint64_t revision = server->store().data().require("shop").position.revision;
  EXPECT_GE(revision, 1990U);
  ASSERT_TRUE(until([&] {
    clock.advance(20);
    return std::all_of(agents.begin(), agents.end(), [&](const auto& agent) { return agent->position().revision == revision; });
  }));
  EXPECT_GT(proxy.links().size(), 100U);  // connections really were lost
  for (int i = 0; i < 50; ++i) {
    SettingSet settings;
    Position position;
    ASSERT_TRUE(published(directory / ("a" + std::to_string(i) + ".shm"), "shop", settings, position));
    std::map<std::string, std::string> found;
    for (const SettingPtr& setting : settings) found[setting->name] = setting->value;
    ASSERT_EQ(found, expected) << i;
    ASSERT_EQ(position.revision, revision);
  }
}

TEST_F(Service, SlowReaderCostsNothingAndHoldsUpNobody) {
  config.heartbeat = 1000;
  start();
  Peer admin(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin.connect());
  ASSERT_TRUE(admin.environment(MessageKind::add_environment, "shop"));
  // Logs in through a proxy that then stops reading from the server.
  Fd stuck = raw_connection(endpoint());
  const int small = 4096;
  ::setsockopt(stuck.get(), SOL_SOCKET, SO_RCVBUF, &small, sizeof small);
  ::fcntl(stuck.get(), F_SETFL, O_NONBLOCK);
  const int stuck_fd = stuck.get();
  auto channel = Channel::create(loop, std::move(stuck), TlsContext::client("agent", secret_of("agent")), false);
  bool welcomed = false;
  Channel::Events events;
  events.ready = [&] { channel->send(MessageKind::hello, Hello{kProtocolVersion, Purpose::agent}); };
  events.message = [&](MessageKind kind, const std::string&) {
    if (kind != MessageKind::welcome) return;
    welcomed = true;
    channel->set_heartbeat(1000000);
    Follow follow;
    follow.environment = "shop";
    follow.agent_name = "stuck";
    channel->send(MessageKind::follow, follow);
  };
  channel->start(std::move(events));
  ASSERT_TRUE(until([&] { return welcomed; }));
  loop.forget(stuck_fd);  // from now on nobody reads there

  Agent agent(loop, agent_config(directory, "quick", {endpoint()}), log);
  ASSERT_TRUE(until([&] { return agent.connected(); }));
  for (std::uint64_t i = 1; i <= 60; ++i) {
    ASSERT_EQ(admin.set("x", std::string(1000000, static_cast<char>('a' + i % 26))), i);
    ASSERT_TRUE(until([&] { return agent.position().revision == i; })) << i;
  }
  auto list = decoded<AgentList>(admin.ask(MessageKind::list_agents, NameRequest{}));
  EXPECT_EQ(list.agents.size(), 2U);
  // After three heartbeats without any progress the server gives up on it.
  for (int i = 0; i < 40; ++i) {
    clock.advance(100);
    for (int j = 0; j < 5; ++j) loop.run_once(1);
  }
  list = decoded<AgentList>(admin.ask(MessageKind::list_agents, NameRequest{}));
  ASSERT_EQ(list.agents.size(), 1U);
  EXPECT_EQ(list.agents[0].name, "quick");
  loop.watch(stuck_fd, 0, [](std::uint32_t) {});  // so that the channel can clean up behind itself
  channel->set_events({});
  channel->fail(Status::ok, "");
}

// ---- Several servers ----

class Installation : public Service {
 protected:
  void SetUp() override {
    Service::SetUp();
    start();
    admin = std::make_unique<Peer>(loop, endpoint(), "admin", Purpose::administration);
    ASSERT_TRUE(admin->connect());
    ASSERT_TRUE(admin->environment(MessageKind::add_environment, "shop"));
  }
  void start_follower(const std::string& store = "follower") {
    ServerConfig settings = server_config(directory / store);
    settings.role = ServerRole::follower;
    settings.primary = endpoint();
    settings.key_file = write_key(directory, "follower");
    if (follower_port != 0) settings.listen = {{"127.0.0.1", follower_port}};
    follower = std::make_unique<Server>(loop, settings, log);
    follower_port = follower->addresses().at(0).port;
  }
  Endpoint follower_endpoint() const { return {"127.0.0.1", follower_port}; }
  bool follower_current() {
    return until([&] {
      clock.advance(20);
      return follower->store().data().info().sequence == server->store().data().info().sequence &&
             follower->store().data().info().tag == server->store().data().info().tag;
    });
  }

  std::unique_ptr<Peer> admin;
  std::unique_ptr<Server> follower;
  std::uint16_t follower_port = 0;
};

TEST_F(Installation, FollowerHasEverythingAndTakesNoChanges) {
  ASSERT_EQ(admin->set("x", "1"), 1U);
  start_follower();
  ASSERT_TRUE(follower_current());
  ASSERT_EQ(admin->set("x", "2"), 2U);
  ASSERT_TRUE(follower_current());
  Peer peer(loop, follower_endpoint(), "admin", Purpose::administration);  // it has the keys, too
  ASSERT_TRUE(peer.connect());
  EXPECT_EQ(peer.welcome.role, ServerRole::follower);
  const auto history = decoded<CommitList>(peer.ask(MessageKind::history, HistoryRequest{"shop", "", 0}));
  EXPECT_EQ(history.commits.size(), 2U);
  EXPECT_EQ(history.commits.at(0).admin, "admin");
  ChangeRequest change;
  change.environment = "shop";
  change.edits.push_back({"x", false, ValueType::string, "3", std::nullopt});
  const auto refusal = decoded<Refusal>(peer.ask(MessageKind::change, change));
  EXPECT_EQ(refusal.status, Status::refused);
  EXPECT_TRUE(refusal.only_primary);
  EXPECT_NE(refusal.text.find(endpoint().text()), std::string::npos) << refusal.text;
  const auto status = decoded<ServerStatus>(peer.ask(MessageKind::status, NameRequest{}));
  EXPECT_EQ(status.role, ServerRole::follower);
  EXPECT_TRUE(status.primary_connected);
  EXPECT_EQ(status.records_behind, 0U);
  // Agents can use it.
  Agent agent(loop, agent_config(directory, "a", {follower_endpoint()}), log);
  EXPECT_TRUE(until([&] { return agent.position().revision == 2; }));
  ASSERT_EQ(admin->set("x", "3"), 3U);
  EXPECT_TRUE(until([&] { return agent.position().revision == 3; }));
  // A follower can not follow a follower.
  Peer chained(loop, follower_endpoint(), "follower", Purpose::follower);
  ASSERT_TRUE(chained.connect());
  chained.channel->send(MessageKind::replicate, Replicate{});
  EXPECT_TRUE(until([&] { return chained.closed; }));
  EXPECT_EQ(chained.close_status, Status::refused);
}

TEST_F(Installation, FollowerCatchesUpAfterBeingAway) {
  start_follower();
  ASSERT_TRUE(follower_current());
  follower.reset();
  for (std::uint64_t i = 1; i <= 50; ++i) ASSERT_EQ(admin->set("x" + std::to_string(i % 7), std::to_string(i)), i);
  ASSERT_TRUE(admin->environment(MessageKind::add_environment, "second"));
  start_follower();
  ASSERT_TRUE(follower_current());
  const auto same = [&] {
    const auto& a = server->store().data().environments();
    const auto& b = follower->store().data().environments();
    if (a.size() != b.size()) return false;
    for (const auto& entry : a) {
      const Environment& mine = entry.second;
      const Environment* other = follower->store().data().find(entry.first);
      if (other == nullptr || mine.position != other->position || mine.settings.size() != other->settings.size()) return false;
      auto it = other->settings.begin();
      for (const SettingPtr& setting : mine.settings) {
        if (encode(*setting) != encode(**it++)) return false;
      }
    }
    return true;
  };
  EXPECT_TRUE(same());
  // A primary that comes back from an old copy of its store: the follower does what the primary says.
  admin.reset();
  server.reset();
  std::filesystem::copy_file(directory / "store/store.vfa", directory / "copy");
  start();
  admin = std::make_unique<Peer>(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin->connect());
  ASSERT_EQ(admin->set("later", "x"), 51U);
  ASSERT_TRUE(follower_current());
  admin.reset();
  server.reset();
  std::filesystem::rename(directory / "copy", directory / "store/store.vfa");
  start();
  admin = std::make_unique<Peer>(loop, endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(admin->connect());
  ASSERT_EQ(admin->set("different", "y"), 51U);  // the same number, but another state
  ASSERT_TRUE(follower_current());
  EXPECT_TRUE(same());
  EXPECT_EQ(find_setting(follower->store().data().require("shop").settings, "later"), nullptr);
}

TEST_F(Installation, FollowerOfAnotherInstallationIsRefused) {
  start_follower();
  ASSERT_TRUE(follower_current());
  follower.reset();
  admin.reset();
  server.reset();
  std::filesystem::remove_all(directory / "store");
  make_store(directory / "store", 99);
  start();
  start_follower();
  for (int i = 0; i < 300; ++i) {
    clock.advance(50);
    loop.run_once(1);
  }
  // It keeps what it has and does not mix it with foreign data.
  EXPECT_NE(follower->store().data().find("shop"), nullptr);
  EXPECT_EQ(follower->store().data().info().id, 7U);
}

TEST_F(Installation, AgentsMoveToTheOtherServerAndBack) {
  ASSERT_EQ(admin->set("x", "1"), 1U);
  start_follower();
  ASSERT_TRUE(follower_current());
  std::vector<std::unique_ptr<Agent>> agents;
  for (int i = 0; i < 6; ++i) {
    agents.push_back(std::make_unique<Agent>(loop, agent_config(directory, "a" + std::to_string(i), {endpoint(), follower_endpoint()}), log));
  }
  const auto all_connected = [&] {
    clock.advance(20);
    return std::all_of(agents.begin(), agents.end(), [](const auto& agent) { return agent->connected() && agent->position().revision == 1; });
  };
  ASSERT_TRUE(until(all_connected));
  admin.reset();
  server.reset();
  loop.run_once(1);
  ASSERT_TRUE(until(all_connected));

  // The follower becomes the primary.
  follower.reset();
  {
    DiskDirectory place(directory / "follower");
    Store store(place, Rules{}, random_number);
    store.promote();
  }
  ServerConfig promoted = server_config(directory / "follower");
  promoted.listen = {follower_endpoint()};
  follower = std::make_unique<Server>(loop, promoted, log);
  Peer boss(loop, follower_endpoint(), "admin", Purpose::administration);
  ASSERT_TRUE(boss.connect());
  ASSERT_EQ(boss.set("x", "after"), 2U);
  EXPECT_TRUE(until([&] {
    clock.advance(20);
    return std::all_of(agents.begin(), agents.end(), [](const auto& agent) { return agent->position().revision == 2; });
  }));
  for (int i = 0; i < 6; ++i) EXPECT_EQ(published_value(directory / ("a" + std::to_string(i) + ".shm"), "x"), "after");
}

TEST_F(Installation, AnOlderServerTakesNothingAway) {
  start_follower();
  ASSERT_TRUE(follower_current());
  follower.reset();
  std::filesystem::copy(directory / "follower", directory / "old", std::filesystem::copy_options::recursive);
  ASSERT_EQ(admin->set("x", "new"), 1U);
  AgentConfig settings = agent_config(directory, "a", {endpoint()});
  {
    Agent agent(loop, settings, log);
    ASSERT_TRUE(until([&] { return agent.position().revision == 1; }));
  }
  admin.reset();
  server.reset();

  // Only a server with an older state answers.
  {
    DiskDirectory place(directory / "old");
    Store store(place, Rules{}, random_number);
    store.promote();
  }
  ServerConfig old = server_config(directory / "old");
  old.listen = {follower_endpoint()};
  Server old_server(loop, old, log);
  settings.servers = {endpoint(), follower_endpoint()};
  Agent agent(loop, settings, log);
  const std::int64_t begin = clock.monotonic();
  while (clock.monotonic() - begin < 55000) {
    clock.advance(200);
    for (int i = 0; i < 4; ++i) loop.run_once(1);
    ASSERT_EQ(published_value(settings.shm_file, "x"), "new");
  }
  // After takeover_delay the agent accepts that the newer state is lost.
  EXPECT_TRUE(until([&] {
    clock.advance(200);
    return published_value(settings.shm_file, "x") == "(missing)";
  }));
  EXPECT_GE(clock.monotonic() - begin, 60000);
  EXPECT_TRUE(until([&] { return agent.connected(); }));
}

// ---- Watching, and the end ----

TEST_F(Installation, WatcherSeesEveryChangeOnce) {
  Peer watcher(loop, endpoint(), "reader", Purpose::administration);
  Peer narrow(loop, endpoint(), "reader1", Purpose::administration);
  ASSERT_TRUE(watcher.connect() && narrow.connect());
  ASSERT_EQ(watcher.ask(MessageKind::watch, NameRequest{"shop", "", false}).first, MessageKind::done);
  ASSERT_EQ(narrow.ask(MessageKind::watch, NameRequest{"shop", "x3", false}).first, MessageKind::done);
  for (std::uint64_t i = 1; i <= 30; ++i) ASSERT_EQ(admin->set("x" + std::to_string(i % 10), std::to_string(i)), i);
  std::vector<std::uint64_t> seen;
  while (seen.size() < 30) {
    const auto answer = watcher.receive();
    ASSERT_EQ(answer.first, MessageKind::commits);
    for (const CommitLine& line : decoded<CommitList>(answer).commits) seen.push_back(line.revision);
  }
  for (std::uint64_t i = 0; i < 30; ++i) EXPECT_EQ(seen[i], i + 1);
  std::vector<std::uint64_t> seen_narrow;
  while (seen_narrow.size() < 3) {
    for (const CommitLine& line : decoded<CommitList>(narrow.receive()).commits) seen_narrow.push_back(line.revision);
  }
  EXPECT_EQ(seen_narrow, (std::vector<std::uint64_t>{3, 13, 23}));
  ASSERT_TRUE(admin->environment(MessageKind::remove_environment, "shop"));
  EXPECT_TRUE(until([&] { return watcher.closed && narrow.closed; }));
  EXPECT_EQ(watcher.close_status, Status::missing);
}

TEST_F(Installation, ConditionalChanges) {
  const auto set_if = [&](const std::string& value, std::uint64_t revision) {
    ChangeRequest request;
    request.environment = "shop";
    request.edits.push_back({"x", false, ValueType::string, value, revision});
    const auto answer = admin->ask(MessageKind::change, request);
    return answer.first == MessageKind::done ? Status::ok : decoded<Refusal>(answer).status;
  };
  EXPECT_EQ(set_if("a", 5), Status::conflict);
  EXPECT_EQ(set_if("a", 0), Status::ok);
  EXPECT_EQ(set_if("b", 0), Status::conflict);
  EXPECT_EQ(set_if("b", 1), Status::ok);
  EXPECT_EQ(set_if("c", 1), Status::conflict);
}

TEST_F(Installation, OrderlyEnd) {
  Agent agent(loop, agent_config(directory, "a", {endpoint()}), log);
  ASSERT_TRUE(until([&] { return agent.connected(); }));
  bool ended = false;
  server->shut_down([&] { ended = true; });
  EXPECT_TRUE(until([&] {
    clock.advance(5);
    return ended;
  }));
  EXPECT_TRUE(until([&] { return admin->closed && !agent.connected(); }));
  EXPECT_NE(admin->close_reason.find("the server stops"), std::string::npos);
  // The store can be opened again at once.
  server.reset();
  start();
  EXPECT_NE(server->store().data().find("shop"), nullptr);
}

TEST_F(Installation, OneStoreOneServer) {
  try {
    const Server second(loop, server_config(directory / "store"), log);
    FAIL() << "two servers use one store";
  } catch (const Error& error) {
    EXPECT_NE(std::string(error.what()).find("in use by another server"), std::string::npos);
  }
  ServerConfig other = server_config(directory / "nothing");
  EXPECT_THROW(Server(loop, other, log), Error);
  make_store(directory / "third");
  other = server_config(directory / "third");
  other.listen = {endpoint()};
  EXPECT_THROW(Server(loop, other, log), Error);  // the port is taken
  other.role = ServerRole::follower;
  other.primary = endpoint();
  other.key_file = write_key(directory, "follower");
  EXPECT_THROW(Server(loop, other, log), Error);  // a store of a primary
}

// ---- on_change ----

// Files that this program got from the one that started it are not the fault of the agent.
std::set<int> open_files() {
  std::set<int> files;
  for (int fd = 0; fd < 1024; ++fd) {
    if (::fcntl(fd, F_GETFD) >= 0) files.insert(fd);
  }
  return files;
}
const std::set<int> kInherited = open_files();

class HookTest : public Installation {
 protected:
  std::string script(const std::string& body) {
    const std::string path = directory / "hook.sh";
    write_text(path, "#!/bin/sh\n" + body);
    ::chmod(path.c_str(), 0755);
    return path;
  }
  bool eventually(const std::function<bool()>& condition) {
    return until([&] {
      if (agent) agent->child_ended();
      return condition();
    });
  }
  std::unique_ptr<Agent> agent;
};

TEST_F(HookTest, GetsTheNamesTogether) {
  AgentConfig settings = agent_config(directory, "a", {endpoint()});
  const std::string out = directory / "out";
  settings.on_change = script("sleep 0.2\necho \"$VITEFA_ENVIRONMENT $VITEFA_REVISION\" $(cat) >> '" + out + "'\n");
  agent = std::make_unique<Agent>(loop, settings, log);
  ASSERT_TRUE(until([&] { return agent->position().identity.sequence != 0; }));
  ASSERT_EQ(admin->set("first", "1"), 1U);
  ASSERT_TRUE(until([&] { return agent->position().revision == 1; }));
  // These arrive while the program still runs, so it is told about them in one go.
  ASSERT_EQ(admin->set("b", "2"), 2U);
  ASSERT_EQ(admin->set("a", "3"), 3U);
  ASSERT_EQ(admin->set("b", "4"), 4U);
  ASSERT_TRUE(eventually([&] { return read_text(out).find("shop 4") != std::string::npos; }));
  EXPECT_EQ(read_text(out), "shop 1 first\nshop 4 a b\n");
}

TEST_F(HookTest, HangingProgramIsStopped) {
  AgentConfig settings = agent_config(directory, "a", {endpoint()});
  const std::string out = directory / "out";
  settings.on_change = script("echo start >> '" + out + "'\ntest \"$VITEFA_REVISION\" = 2 && exit\ntrap '' TERM\nsleep 1000 &\nwait\nsleep 1000\n");
  settings.on_change_timeout = 1000;
  agent = std::make_unique<Agent>(loop, settings, log);
  ASSERT_TRUE(until([&] { return agent->position().identity.sequence != 0; }));
  ASSERT_EQ(admin->set("x", "1"), 1U);
  ASSERT_TRUE(eventually([&] { return read_text(out) == "start\n"; }));
  ASSERT_EQ(admin->set("x", "2"), 2U);
  ASSERT_TRUE(until([&] { return agent->position().revision == 2; }));
  // SIGTERM has no effect on this one, SIGKILL has; then the next one starts.
  EXPECT_TRUE(eventually([&] {
    clock.advance(20);
    return read_text(out) == "start\nstart\n";
  }));
}

TEST_F(HookTest, SecretsOfTheAgentStayInside) {
  // No open files besides 0, 1 and 2. Listed are those of `ls`, which gets what the agent has handed on: the shell
  // itself also has some of its own, for the script and for redirections, and closes them for its programs.
  AgentConfig settings = agent_config(directory, "a", {endpoint()});
  const std::string out = directory / "out";
  settings.on_change = script("ls -l /proc/self/fd > '" + out + ".new'\nmv '" + out + ".new' '" + out + "'\n");
  agent = std::make_unique<Agent>(loop, settings, log);
  ASSERT_TRUE(until([&] { return agent->position().identity.sequence != 0; }));
  ASSERT_EQ(admin->set("x", "1"), 1U);
  ASSERT_TRUE(eventually([&] { return !read_text(out).empty(); }));
  std::istringstream list(read_text(out));
  int found = 0;
  for (std::string line; std::getline(list, line);) {
    const std::size_t arrow = line.find(" -> ");
    if (arrow == std::string::npos) continue;
    ++found;
    const int fd = std::stoi(line.substr(line.rfind(' ', arrow - 1) + 1));
    const std::string target = line.substr(arrow + 4);
    // `ls` has the directory open that it lists.
    if (target.find("/proc/") == 0 && target.rfind("/fd") == target.size() - 3) continue;
    EXPECT_TRUE(fd <= 2 || kInherited.count(fd) != 0) << line;
  }
  EXPECT_GE(found, 3);
}

}  // namespace
}  // namespace vitefa::test
