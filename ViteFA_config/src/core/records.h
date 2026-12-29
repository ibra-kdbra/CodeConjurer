#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/bytes.h"
#include "core/model.h"

namespace vitefa {

// What is written to the store and sent to followers. Every record starts with a head. Records of a running store
// are numbered without gaps; the ones that describe the state at the start of a file have the number 0 and are closed
// by `state_end`, so that a file that lost its end is not taken for a smaller state.
enum class RecordKind : std::uint8_t { store, environment, environment_removed, commit, key, key_removed, state_end };
constexpr int enum_count(RecordKind) { return 7; }

struct Nothing {
  template <class Self, class Archive>
  static void visit(Self&, Archive&) {}
};

struct RecordHead {
  RecordKind kind = RecordKind::store;
  std::uint64_t sequence = 0;
  std::uint64_t tag = 0;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.kind, self.sequence, self.tag);
  }
};

enum class ServerRole : std::uint8_t { primary, follower };
constexpr int enum_count(ServerRole) { return 2; }

struct StoreInfo {
  std::uint64_t id = 0;  // the same for a primary and its followers
  ServerRole role = ServerRole::primary;
  std::string server_name;
  std::uint64_t environment_counter = 0;
  std::uint64_t sequence = 0;  // last numbered record that is contained in the state
  std::uint64_t tag = 0;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.id, self.role, self.server_name, self.environment_counter, self.sequence, self.tag);
  }
};

struct EnvironmentRecord {
  std::string name;
  Position position;
  std::int64_t created = 0;
  std::int64_t changed = 0;
  std::vector<Setting> settings;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name, self.position, self.created, self.changed, self.settings);
  }
};

struct EnvironmentRemovedRecord {
  std::string name;
  Identity identity;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name, self.identity);
  }
};

struct NewValue {
  ValueType type = ValueType::string;
  std::string value;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.type, self.value);
  }
};

struct SettingChange {
  std::string name;
  std::optional<NewValue> after;  // empty: deleted
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name, self.after);
  }
};

struct CommitRecord {
  std::string environment;
  Position position;  // after the change
  std::int64_t time = 0;
  std::string admin;
  std::string comment;
  std::vector<SettingChange> changes;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.environment, self.position, self.time, self.admin, self.comment, self.changes);
  }
};

struct KeyRemovedRecord {
  std::string name;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name);
  }
};

template <class Body>
std::string encode_record(const RecordHead& head, const Body& body) {
  Encoder encoder;
  encoder(head, body);
  return encoder.take();
}

}  // namespace vitefa
