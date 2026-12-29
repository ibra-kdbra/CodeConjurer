#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/model.h"
#include "core/records.h"

namespace vitefa {

struct Rules {
  std::uint64_t history = 1000;                            // changes that are kept for each environment
  std::uint64_t max_environment_size = std::uint64_t{64} << 20;  // names and values; also the limit for old values

  // For work on a store without its configuration: nothing may be dropped from the history then.
  static Rules unlimited() { return {UINT64_MAX, UINT64_MAX}; }
};

struct Edit {
  std::string name;
  bool remove = false;
  ValueType type = ValueType::string;
  std::string value;
  std::optional<std::uint64_t> if_revision;
  template <class Self, class Archive>
  static void visit(Self& self, Archive& ar) {
    ar(self.name, self.remove, self.type, self.value, self.if_revision);
  }
};

// The complete state of a store in memory. It only changes by applying records, so that a running server, a restarted
// one and a follower come to the same state. The plan_... functions check a wish and return the record for it.
class Database {
 public:
  struct Touched {
    enum class What { environment, key, everything };
    What what = What::everything;
    std::string name;
  };

  explicit Database(Rules rules) : rules_(rules) {}

  const StoreInfo& info() const { return info_; }
  bool complete() const { return complete_; }  // all records of the state at the start were applied
  const Rules& rules() const { return rules_; }
  void set_rules(Rules rules);
  const std::map<std::string, Environment, std::less<>>& environments() const { return environments_; }
  const std::map<std::string, Key, std::less<>>& keys() const { return keys_; }
  const Environment* find(std::string_view name) const;
  const Environment& require(std::string_view name) const;  // throws Error(missing)
  const Key* find_key(std::string_view name) const;
  std::uint64_t live_bytes() const { return live_bytes_; }

  // Both throw std::invalid_argument if the record does not fit to the state, which then stays as it was.
  Touched apply(std::string_view record) { return process(record, true); }
  void verify(std::string_view record) { process(record, false); }

  // An empty result means that nothing would change.
  std::vector<Change> plan_changes(const Environment& environment, const std::vector<Edit>& edits, bool prune, std::int64_t now,
                                   const std::string& admin) const;
  std::vector<Change> plan_rollback(const Environment& environment, std::uint64_t revision, std::int64_t now,
                                    const std::string& admin) const;

 private:
  Touched process(std::string_view record, bool perform);
  void process_environment(EnvironmentRecord record, bool numbered, bool perform);
  void process_commit(CommitRecord record, bool perform);
  void trim_history(Environment& environment);
  void check_size(const Environment& environment, const std::vector<Change>& changes) const;

  Rules rules_;
  StoreInfo info_;
  bool complete_ = false;
  std::map<std::string, Environment, std::less<>> environments_;
  std::map<std::string, Key, std::less<>> keys_;
  std::uint64_t live_bytes_ = 0;
};

// Yields the records that rebuild a database, one after the other. It holds references to the settings only, so the
// database can go on changing meanwhile.
class SnapshotSource {
 public:
  explicit SnapshotSource(const Database& database);
  const StoreInfo& info() const { return info_; }
  void set_info(const StoreInfo& info) { info_ = info; }
  bool next(std::string& record);

 private:
  StoreInfo info_;
  std::vector<Key> keys_;
  std::vector<Environment> environments_;
  bool started_ = false;
  bool finished_ = false;
  std::size_t key_ = 0;
  std::size_t environment_ = 0;
  std::size_t commit_ = 0;  // 0: the environment itself comes next
};

// What an agent or a watching administrator lacks.
struct Difference {
  enum class Kind { current, changes, complete, behind, missing };
  Kind kind = Kind::missing;
  Position target;
  std::vector<Change> changes;  // for `changes`: the last state of each touched setting, `before` stays empty
};

// `behind` means that the other side knows more than this database: nothing may be deleted there because of it.
Difference compare_state(const Database& database, std::string_view environment, const Position& theirs);

}  // namespace vitefa
