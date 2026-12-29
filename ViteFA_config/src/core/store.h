#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/database.h"
#include "core/storage.h"

namespace vitefa {

using Random = std::function<std::uint64_t()>;

struct ChangeResult {
  std::uint64_t revision = 0;  // of the environment afterwards
  std::vector<Change> changes;  // empty: nothing had to be changed
};

// A database that survives. Each change is appended to one file and synchronised before it becomes visible; from time
// to time the file is replaced by a shorter one with the same content. A copy of the file made at any moment is a
// complete store.
class Store {
 public:
  static constexpr const char* kFile = "store.vfa";
  static constexpr const char* kNewFile = "store.new";

  struct Recent {
    std::uint64_t sequence = 0;
    std::uint64_t tag = 0;
    std::shared_ptr<const std::string> record;
  };
  using Observer = std::function<void(const Database::Touched&)>;

  static bool exists(Directory& directory);
  static void create(Directory& directory, const StoreInfo& info, const std::vector<Key>& keys);

  // Throws Error if there is no store or if it is damaged.
  Store(Directory& directory, Rules rules, Random random);

  const Database& data() const { return *database_; }
  const std::vector<std::string>& warnings() const { return warnings_; }
  const std::deque<Recent>& recent() const { return recent_; }
  void set_observer(Observer observer) { observer_ = std::move(observer); }
  void set_rules(Rules rules) { database_->set_rules(rules); }

  void add_environment(const std::string& name, std::int64_t now);
  void remove_environment(const std::string& name, bool force);
  ChangeResult change(const std::string& environment, const std::vector<Edit>& edits, bool prune, std::int64_t now,
                      const std::string& admin, const std::string& comment);
  ChangeResult rollback(const std::string& environment, std::uint64_t revision, std::int64_t now, const std::string& admin,
                        const std::string& comment);
  void add_key(const Key& key);
  void remove_key(const std::string& name);

  // For followers: records as the primary made them, or a complete new state.
  void append(std::string record);
  void begin_replacement();
  void add_to_replacement(std::string_view record);
  void finish_replacement();
  void drop_replacement();

  void promote();
  void compact();

 private:
  RecordHead next_head(RecordKind kind);
  ChangeResult commit_changes(const Environment& environment, std::vector<Change> changes, std::int64_t now,
                              const std::string& admin, const std::string& comment);
  void load();
  void remember(std::string record);
  void rewrite(SnapshotSource source);
  void compact_if_worthwhile();

  Directory& directory_;
  Random random_;
  Observer observer_;
  std::unique_ptr<Database> database_;
  std::unique_ptr<StoredFile> file_;
  std::uint64_t good_size_ = 0;
  std::uint64_t compact_at_ = 0;
  bool tail_dirty_ = false;       // bytes of a failed change may follow after good_size_
  bool directory_dirty_ = false;  // a rename is not known to be on disk
  std::vector<std::string> warnings_;
  std::deque<Recent> recent_;
  std::uint64_t recent_bytes_ = 0;

  std::unique_ptr<StoredFile> replacement_file_;
  std::unique_ptr<Database> replacement_;
};

}  // namespace vitefa
