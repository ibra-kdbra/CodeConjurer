#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"

namespace vitefa {

enum class ValueType : std::uint8_t { string, json, list, map };
constexpr int enum_count(ValueType) { return 4; }
const char* type_name(ValueType type);
std::optional<ValueType> parse_type(std::string_view name);

// Checks text, size and JSON rules. Throws Error(usage) with the name of the setting in the message.
void require_value(std::string_view setting, ValueType type, std::string_view value);

// Tells an environment from another one of the same name that existed before it. The sequence counts all
// environments of a store, so a higher one was created later.
struct Identity {
  std::uint64_t sequence = 0;  // 0: no environment
  std::uint64_t random = 0;

  bool operator==(const Identity& other) const { return sequence == other.sequence && random == other.random; }
  bool operator!=(const Identity& other) const { return !(*this == other); }
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.sequence, self.random);
  }
};

// A state of an environment. The random tag of the change that led to it tells apart two servers that counted on
// separately from the same revision, for example after the promotion of a follower.
struct Position {
  Identity identity;
  std::uint64_t revision = 0;
  std::uint64_t tag = 0;

  bool operator==(const Position& other) const {
    return identity == other.identity && revision == other.revision && tag == other.tag;
  }
  bool operator!=(const Position& other) const { return !(*this == other); }
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.identity, self.revision, self.tag);
  }
};

struct Setting {
  std::string name;
  ValueType type = ValueType::string;
  std::string value;
  std::uint64_t revision = 0;
  std::int64_t created = 0;  // milliseconds since 1970
  std::int64_t changed = 0;
  std::string admin;

  std::uint64_t bytes() const { return name.size() + value.size(); }
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name, self.type, self.value, self.revision, self.created, self.changed, self.admin);
  }
};

// Settings are never changed in place. States, history and running transfers share them.
using SettingPtr = std::shared_ptr<const Setting>;

struct ByName {
  using is_transparent = void;
  bool operator()(const SettingPtr& a, const SettingPtr& b) const { return a->name < b->name; }
  bool operator()(const SettingPtr& a, std::string_view b) const { return a->name < b; }
  bool operator()(std::string_view a, const SettingPtr& b) const { return a < b->name; }
};
using SettingSet = std::set<SettingPtr, ByName>;

SettingPtr find_setting(const SettingSet& settings, std::string_view name);
void put_setting(SettingSet& settings, SettingPtr setting);
void erase_setting(SettingSet& settings, std::string_view name);

struct Change {
  SettingPtr before;  // null: did not exist
  SettingPtr after;   // null: deleted

  const std::string& name() const { return after ? after->name : before->name; }
};

struct Commit {
  std::uint64_t revision = 0;
  std::uint64_t tag = 0;
  std::int64_t time = 0;
  std::string admin;
  std::string comment;
  std::vector<Change> changes;
};
using CommitPtr = std::shared_ptr<const Commit>;

struct Environment {
  std::string name;
  Position position;
  std::int64_t created = 0;
  std::int64_t changed = 0;
  SettingSet settings;
  std::uint64_t bytes = 0;  // names and values

  std::deque<CommitPtr> history;  // revisions without gaps, the last one is position.revision
  std::uint64_t history_bytes = 0;
  std::uint64_t base_revision = 0;  // the state before history.front()
  std::uint64_t base_tag = 0;
};

enum class Role : std::uint8_t { admin, reader, agent, follower };
constexpr int enum_count(Role) { return 4; }
const char* role_name(Role role);
std::optional<Role> parse_role(std::string_view name);

struct Key {
  std::string name;
  Role role = Role::reader;
  std::vector<std::string> environments;  // empty: all
  std::string secret;
  std::int64_t created = 0;

  bool allows(std::string_view environment) const;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name, self.role, self.environments, self.secret, self.created);
  }
};

}  // namespace vitefa
