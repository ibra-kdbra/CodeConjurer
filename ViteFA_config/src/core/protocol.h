#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/database.h"
#include "core/model.h"

namespace vitefa {

constexpr std::uint16_t kProtocolVersion = 1;

enum class MessageKind : std::uint8_t {
  alive,  // empty; may stand between the parts of another message
  hello,
  welcome,
  goodbye,
  // requests of administrators
  add_environment,
  remove_environment,
  list_environments,
  show_environment,
  change,
  get,
  list,
  history,
  rollback,
  watch,
  list_agents,
  status,
  add_key,
  list_keys,
  remove_key,
  // answers
  done,
  failure,
  environments,
  environment,
  settings,
  commits,
  agents,
  server_status,
  keys,
  // agents
  follow,
  update,
  lower_state,
  no_environment,
  confirm,
  // followers
  replicate,
  record,
};
constexpr int enum_count(MessageKind) { return static_cast<int>(MessageKind::record) + 1; }

enum class Purpose : std::uint8_t { administration, agent, follower };
constexpr int enum_count(Purpose) { return 3; }

struct Hello {
  std::uint16_t version = kProtocolVersion;
  Purpose purpose = Purpose::administration;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.version, self.purpose);
  }
};

struct Welcome {
  std::string server_name;
  ServerRole role = ServerRole::primary;
  std::uint32_t heartbeat = 0;  // milliseconds
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.server_name, self.role, self.heartbeat);
  }
};

// Goodbye and failure.
struct Refusal {
  Status status = Status::refused;
  std::string text;
  bool only_primary = false;  // another server may accept this request
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.status, self.text, self.only_primary);
  }
};
constexpr int enum_count(Status) { return 7; }

// A message with one or two names, or with nothing at all.
struct NameRequest {
  std::string environment;
  std::string name;
  bool force = false;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.environment, self.name, self.force);
  }
};

struct ChangeRequest {
  std::string environment;
  std::string comment;
  bool prune = false;
  bool only_show = false;
  std::vector<Edit> edits;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.environment, self.comment, self.prune, self.only_show, self.edits);
  }
};

struct ListRequest {
  std::string environment;
  std::string pattern;
  std::uint64_t limit = 0;  // 0: all
  bool names_only = false;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.environment, self.pattern, self.limit, self.names_only);
  }
};

struct HistoryRequest {
  std::string environment;
  std::string name;  // empty: all settings
  std::uint64_t limit = 0;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.environment, self.name, self.limit);
  }
};

struct RollbackRequest {
  std::string environment;
  std::uint64_t revision = 0;
  std::string comment;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.environment, self.revision, self.comment);
  }
};

struct ChangeLine {
  std::string name;
  std::optional<NewValue> before;
  std::optional<NewValue> after;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name, self.before, self.after);
  }
};

struct Done {
  std::uint64_t revision = 0;
  bool changed = false;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.revision, self.changed);
  }
};

struct EnvironmentList {
  std::vector<std::string> names;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.names);
  }
};

struct EnvironmentInfo {
  std::string name;
  std::uint64_t revision = 0;
  std::uint64_t oldest_revision = 0;
  std::uint64_t settings = 0;
  std::uint64_t bytes = 0;
  std::int64_t created = 0;
  std::int64_t changed = 0;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name, self.revision, self.oldest_revision, self.settings, self.bytes, self.created, self.changed);
  }
};

struct SettingList {
  std::uint64_t revision = 0;
  std::vector<Setting> settings;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.revision, self.settings);
  }
};

struct CommitLine {
  std::uint64_t revision = 0;
  std::int64_t time = 0;
  std::string admin;
  std::string comment;
  std::vector<ChangeLine> changes;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.revision, self.time, self.admin, self.comment, self.changes);
  }
};

struct CommitList {
  std::vector<CommitLine> commits;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.commits);
  }
};

enum class AgentState : std::uint8_t { ok, too_small, waiting, no_environment };
constexpr int enum_count(AgentState) { return 4; }

struct AgentLine {
  std::string name;
  std::string address;
  std::string environment;
  std::uint64_t revision = 0;
  std::int64_t since = 0;
  AgentState state = AgentState::waiting;
  bool behind = false;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name, self.address, self.environment, self.revision, self.since, self.state, self.behind);
  }
};

struct AgentList {
  std::vector<AgentLine> agents;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.agents);
  }
};

struct ServerStatus {
  std::string name;
  ServerRole role = ServerRole::primary;
  std::string version;
  std::int64_t uptime = 0;  // milliseconds
  std::uint64_t connections = 0;
  std::string primary;            // the rest only for followers
  bool primary_connected = false;
  std::uint64_t records_behind = 0;
  std::int64_t primary_contact = 0;  // unix milliseconds, 0: never
  std::vector<EnvironmentInfo> environments;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name, self.role, self.version, self.uptime, self.connections, self.primary, self.primary_connected,
       self.records_behind, self.primary_contact, self.environments);
  }
};

struct KeyList {
  std::vector<Key> keys;  // without secrets
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.keys);
  }
};

struct Follow {
  std::string environment;
  std::string agent_name;
  Position position;
  bool accept_lower = false;  // all servers have less than this agent, so it takes what there is
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.environment, self.agent_name, self.position, self.accept_lower);
  }
};

struct UpdateItem {
  std::string name;
  bool removed = false;
  ValueType type = ValueType::string;
  std::uint64_t revision = 0;
  std::string value;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name, self.removed, self.type, self.revision, self.value);
  }
};

struct Update {
  bool complete = false;  // otherwise only what differs from the last state that was sent
  Position from;
  Position target;
  std::vector<UpdateItem> items;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.complete, self.from, self.target, self.items);
  }
};

struct LowerState {
  Position position;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.position);
  }
};

struct Confirm {
  Position position;
  std::uint64_t published_revision = 0;
  AgentState state = AgentState::ok;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.position, self.published_revision, self.state);
  }
};

struct Replicate {
  std::uint64_t store_id = 0;  // 0: nothing was received yet
  std::uint64_t sequence = 0;
  std::uint64_t tag = 0;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.store_id, self.sequence, self.tag);
  }
};

enum class RecordPhase : std::uint8_t { current, change, state_begin, state_part, state_end };
constexpr int enum_count(RecordPhase) { return 5; }

struct RecordMessage {
  RecordPhase phase = RecordPhase::current;
  std::uint64_t newest = 0;  // sequence of the primary
  std::string record;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.phase, self.newest, self.record);
  }
};

// ---- Framing ----

// A message travels as one or more frames of at most kMaxFrame bytes:
//     kind (1)  more follows (1)  zero (2)  length (4)  content
constexpr std::size_t kFrameHeader = 8;
constexpr std::size_t kMaxFrame = std::size_t{1} << 16;

std::string frame_header(MessageKind kind, bool more, std::size_t length);

class ProtocolError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Turns any division of the byte stream back into messages. Memory grows with the bytes that have arrived, never with
// a length that was only announced.
class FrameReader {
 public:
  using Handler = std::function<void(MessageKind, std::string)>;
  explicit FrameReader(std::size_t max_message) : max_message_(max_message) {}
  void set_max_message(std::size_t size) { max_message_ = size; }

  // Throws ProtocolError. Calls the handler for each complete message; `alive` messages too.
  void feed(std::string_view bytes, const Handler& handler);

 private:
  std::size_t max_message_;
  std::string header_;
  std::size_t missing_ = 0;  // of the current frame
  bool in_frame_ = false;
  bool more_ = false;
  bool open_ = false;  // a message has begun and is not complete
  MessageKind kind_ = MessageKind::alive;
  std::string message_;
};

// Produces the parts of a message whose last member is a list, without holding all of it in memory.
// Appends to the text and returns false after the last part.
using Producer = std::function<bool(std::string&)>;

template <class MakeItem>
Producer list_producer(std::string head, std::size_t count, MakeItem make_item) {
  Encoder encoder;
  encoder(static_cast<std::uint32_t>(count));
  head += encoder.take();
  return [head = std::move(head), count, make_item = std::move(make_item), next = std::size_t{0}](std::string& out) mutable {
    out += head;
    head.clear();
    Encoder items;
    while (next < count && items.out().size() < kMaxFrame) items(make_item(next++));
    out += items.out();
    return next < count;
  };
}

}  // namespace vitefa
