#include "core/database.h"

#include <algorithm>
#include <stdexcept>

#include "core/json.h"
#include "core/limits.h"
#include "core/text.h"

namespace vitefa {
namespace {

constexpr std::uint64_t kOverhead = 64;  // rough size of a record without names and values

[[noreturn]] void contradiction(const std::string& text) { throw std::invalid_argument(text); }

std::uint64_t old_bytes(const Commit& commit) {
  std::uint64_t sum = 0;
  for (const Change& change : commit.changes) sum += change.name().size() + (change.before ? change.before->bytes() : 0);
  return sum;
}

SettingPtr next_setting(const SettingPtr& before, const std::string& name, ValueType type, std::string value,
                        std::uint64_t revision, std::int64_t now, const std::string& admin) {
  auto setting = std::make_shared<Setting>();
  setting->name = name;
  setting->type = type;
  setting->value = std::move(value);
  setting->revision = revision;
  setting->created = before ? before->created : now;
  setting->changed = now;
  setting->admin = admin;
  return setting;
}

bool same_content(const SettingPtr& a, const SettingPtr& b) {
  if (!a || !b) return a == b;
  return a->type == b->type && a->value == b->value;
}

SettingSet settings_at(const Environment& environment, std::uint64_t revision) {
  SettingSet settings = environment.settings;
  for (auto commit = environment.history.rbegin(); commit != environment.history.rend(); ++commit) {
    if ((*commit)->revision <= revision) break;
    for (const Change& change : (*commit)->changes) {
      if (change.before) {
        put_setting(settings, change.before);
      } else {
        erase_setting(settings, change.name());
      }
    }
  }
  return settings;
}

}  // namespace

const Environment* Database::find(std::string_view name) const {
  const auto found = environments_.find(name);
  return found == environments_.end() ? nullptr : &found->second;
}

const Environment& Database::require(std::string_view name) const {
  const Environment* environment = find(name);
  if (environment == nullptr) throw Error(Status::missing, "environment '" + printable(name) + "' does not exist");
  return *environment;
}

const Key* Database::find_key(std::string_view name) const {
  const auto found = keys_.find(name);
  return found == keys_.end() ? nullptr : &found->second;
}

void Database::set_rules(Rules rules) {
  rules_ = rules;
  for (auto& entry : environments_) trim_history(entry.second);
}

void Database::trim_history(Environment& environment) {
  // The newest change always stays: whoever watches the environment gets it from here.
  while (environment.history.size() > 1 &&
         (environment.history.size() > rules_.history || environment.history_bytes > rules_.max_environment_size)) {
    const Commit& oldest = *environment.history.front();
    const std::uint64_t bytes = old_bytes(oldest);
    environment.history_bytes -= bytes;
    live_bytes_ -= bytes + kOverhead;
    environment.base_revision = oldest.revision;
    environment.base_tag = oldest.tag;
    environment.history.pop_front();
  }
}

Database::Touched Database::process(std::string_view record, bool perform) {
  Decoder decoder(record);
  RecordHead head;
  decoder(head);
  const auto read = [&](auto body) {
    decoder(body);
    if (!decoder.complete()) contradiction("a record can not be decoded");
    return body;
  };
  if (!decoder.ok()) contradiction("a record without a valid head");
  const bool numbered = head.sequence != 0;
  if (numbered != complete_) contradiction(complete_ ? "a record without a number" : "the state at the start is not complete");
  if ((head.kind == RecordKind::store) != (info_.id == 0)) contradiction("the store is not described exactly once");
  if (numbered && head.sequence != info_.sequence + 1) {
    contradiction("record " + std::to_string(head.sequence) + " follows record " + std::to_string(info_.sequence));
  }

  Touched touched;
  switch (head.kind) {
    case RecordKind::store: {
      const StoreInfo info = read(StoreInfo{});
      if (info.id == 0) contradiction("the store has no identity");
      if (perform) info_ = info;
      return touched;
    }
    case RecordKind::environment: {
      auto body = read(EnvironmentRecord{});
      touched = {Touched::What::environment, body.name};
      process_environment(std::move(body), numbered, perform);
      break;
    }
    case RecordKind::environment_removed: {
      const auto body = read(EnvironmentRemovedRecord{});
      const auto found = environments_.find(body.name);
      if (found == environments_.end() || found->second.position.identity != body.identity) {
        contradiction("an unknown environment is removed");
      }
      touched = {Touched::What::environment, body.name};
      if (!perform) break;
      const Environment& gone = found->second;
      live_bytes_ -= gone.bytes + gone.history_bytes + kOverhead * (1 + gone.settings.size() + gone.history.size());
      environments_.erase(found);
      break;
    }
    case RecordKind::commit: {
      auto body = read(CommitRecord{});
      touched = {Touched::What::environment, body.environment};
      process_commit(std::move(body), perform);
      break;
    }
    case RecordKind::key: {
      const auto body = read(Key{});
      if (!check_key_name(body.name).empty() || keys_.count(body.name) != 0) contradiction("a key is added twice");
      touched = {Touched::What::key, body.name};
      if (!perform) break;
      keys_.emplace(body.name, body);
      live_bytes_ += kOverhead * 2;
      break;
    }
    case RecordKind::key_removed: {
      const auto body = read(KeyRemovedRecord{});
      if (keys_.count(body.name) == 0) contradiction("an unknown key is removed");
      touched = {Touched::What::key, body.name};
      if (!perform) break;
      keys_.erase(body.name);
      live_bytes_ -= kOverhead * 2;
      break;
    }
    case RecordKind::state_end:
      read(Nothing{});
      if (numbered) contradiction("the end of the state has a number");
      if (perform) complete_ = true;
      break;
  }
  if (numbered && perform) {
    info_.sequence = head.sequence;
    info_.tag = head.tag;
  }
  return touched;
}

void Database::process_environment(EnvironmentRecord record, bool numbered, bool perform) {
  if (!check_environment_name(record.name).empty()) contradiction("an environment has a wrong name");
  if (environments_.count(record.name) != 0) contradiction("an environment is created twice");
  if (record.position.identity.sequence == 0) contradiction("an environment has no identity");
  if (numbered && record.position.identity.sequence <= info_.environment_counter) contradiction("an environment has an old identity");
  Environment environment;
  environment.name = record.name;
  environment.position = record.position;
  environment.created = record.created;
  environment.changed = record.changed;
  environment.base_revision = record.position.revision;
  environment.base_tag = record.position.tag;
  for (Setting& setting : record.settings) {
    if (!check_setting_name(setting.name).empty() || setting.value.size() > kMaxValue) contradiction("a setting is not valid");
    environment.bytes += setting.bytes();
    environment.settings.insert(environment.settings.end(), std::make_shared<const Setting>(std::move(setting)));
  }
  if (environment.settings.size() != record.settings.size()) contradiction("a setting exists twice");
  if (!perform) return;
  live_bytes_ += environment.bytes + kOverhead * (1 + environment.settings.size());
  info_.environment_counter = std::max(info_.environment_counter, record.position.identity.sequence);
  environments_.emplace(record.name, std::move(environment));
}

void Database::process_commit(CommitRecord record, bool perform) {
  const auto found = environments_.find(record.environment);
  if (found == environments_.end() || found->second.position.identity != record.position.identity) {
    contradiction("a change belongs to an unknown environment");
  }
  Environment& environment = found->second;
  if (record.position.revision != environment.position.revision + 1) contradiction("a revision is missing");
  for (std::size_t i = 0; i < record.changes.size(); ++i) {
    const SettingChange& wish = record.changes[i];
    if (!check_setting_name(wish.name).empty()) contradiction("a setting is not valid");
    if (i > 0 && !(record.changes[i - 1].name < wish.name)) contradiction("the changes are not in order");
    if (!wish.after && !find_setting(environment.settings, wish.name)) contradiction("a setting that does not exist is deleted");
    if (wish.after && wish.after->value.size() > kMaxValue) contradiction("a value is too long");
  }
  if (!perform) return;
  auto commit = std::make_shared<Commit>();
  commit->revision = record.position.revision;
  commit->tag = record.position.tag;
  commit->time = record.time;
  commit->admin = record.admin;
  commit->comment = record.comment;
  for (SettingChange& wish : record.changes) {
    Change change;
    change.before = find_setting(environment.settings, wish.name);
    if (change.before) environment.bytes -= change.before->bytes();
    if (wish.after) {
      change.after = next_setting(change.before, wish.name, wish.after->type, std::move(wish.after->value), commit->revision,
                                  record.time, record.admin);
      environment.bytes += change.after->bytes();
      put_setting(environment.settings, change.after);
    } else {
      erase_setting(environment.settings, wish.name);
    }
    live_bytes_ += (change.after ? change.after->bytes() + kOverhead : 0);
    live_bytes_ -= (change.before ? change.before->bytes() + kOverhead : 0);
    commit->changes.push_back(std::move(change));
  }
  environment.position = record.position;
  environment.changed = record.time;
  const std::uint64_t bytes = old_bytes(*commit);
  environment.history_bytes += bytes;
  live_bytes_ += bytes + kOverhead;
  environment.history.push_back(std::move(commit));
  trim_history(environment);
}

void Database::check_size(const Environment& environment, const std::vector<Change>& changes) const {
  std::uint64_t bytes = environment.bytes;
  std::uint64_t count = environment.settings.size();
  for (const Change& change : changes) {
    if (change.after) {
      bytes += change.after->bytes();
      ++count;
    }
    if (change.before) {
      bytes -= change.before->bytes();
      --count;
    }
  }
  if (bytes > rules_.max_environment_size && bytes > environment.bytes) {
    throw Error(Status::refused, "environment '" + environment.name + "' would have " + std::to_string(bytes) +
                                     " bytes of names and values, " + std::to_string(rules_.max_environment_size) + " are allowed");
  }
  if (count > kMaxSettings && count > environment.settings.size()) {
    throw Error(Status::refused, "environment '" + environment.name + "' would have " + std::to_string(count) + " settings, " +
                                     std::to_string(kMaxSettings) + " are allowed");
  }
}

std::vector<Change> Database::plan_changes(const Environment& environment, const std::vector<Edit>& edits, bool prune,
                                           std::int64_t now, const std::string& admin) const {
  std::vector<Change> changes;
  std::map<std::string_view, const Edit*> wishes;
  for (const Edit& edit : edits) {
    const std::string problem = check_setting_name(edit.name);
    if (!problem.empty()) throw Error(Status::usage, problem);
    if (!wishes.emplace(edit.name, &edit).second) {
      throw Error(Status::usage, "setting '" + printable(edit.name) + "' is changed twice");
    }
    const SettingPtr before = find_setting(environment.settings, edit.name);
    const std::uint64_t revision = before ? before->revision : 0;
    if (edit.if_revision && *edit.if_revision != revision) {
      const std::string expected = std::to_string(*edit.if_revision);
      throw Error(Status::conflict, before ? "setting '" + edit.name + "' has revision " + std::to_string(revision) + ", not " + expected
                                           : "setting '" + edit.name + "' does not exist (revision 0), expected was revision " + expected);
    }
    if (edit.remove) {
      if (!before) {
        throw Error(Status::missing, "setting '" + edit.name + "' does not exist in environment '" + environment.name + "'");
      }
      changes.push_back({before, nullptr});
      continue;
    }
    require_value(edit.name, edit.type, edit.value);
    if (before && before->type == edit.type && before->value == edit.value) continue;
    changes.push_back({before, next_setting(before, edit.name, edit.type, edit.value, environment.position.revision + 1, now, admin)});
  }
  if (prune) {
    for (const SettingPtr& setting : environment.settings) {
      if (wishes.count(setting->name) == 0) changes.push_back({setting, nullptr});
    }
  }
  std::sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.name() < b.name(); });
  check_size(environment, changes);
  return changes;
}

std::vector<Change> Database::plan_rollback(const Environment& environment, std::uint64_t revision, std::int64_t now,
                                            const std::string& admin) const {
  if (revision > environment.position.revision) {
    throw Error(Status::missing, "environment '" + environment.name + "' has no revision " + std::to_string(revision) +
                                     ", the newest is " + std::to_string(environment.position.revision));
  }
  if (revision < environment.base_revision) {
    throw Error(Status::missing, "revision " + std::to_string(revision) + " of environment '" + environment.name +
                                     "' is not in the history any more, the oldest is " + std::to_string(environment.base_revision));
  }
  const SettingSet wanted = settings_at(environment, revision);
  std::vector<Change> changes;
  const auto add = [&](const SettingPtr& before, const SettingPtr& after) {
    if (same_content(before, after)) return;
    changes.push_back({before, after ? next_setting(before, after->name, after->type, after->value,
                                                    environment.position.revision + 1, now, admin)
                                     : nullptr});
  };
  for (const SettingPtr& setting : environment.settings) add(setting, find_setting(wanted, setting->name));
  for (const SettingPtr& setting : wanted) {
    if (!find_setting(environment.settings, setting->name)) add(nullptr, setting);
  }
  std::sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.name() < b.name(); });
  check_size(environment, changes);
  return changes;
}

SnapshotSource::SnapshotSource(const Database& database) : info_(database.info()) {
  for (const auto& entry : database.keys()) keys_.push_back(entry.second);
  for (const auto& entry : database.environments()) environments_.push_back(entry.second);
}

bool SnapshotSource::next(std::string& record) {
  if (!started_) {
    started_ = true;
    record = encode_record({RecordKind::store, 0, 0}, info_);
    return true;
  }
  if (key_ < keys_.size()) {
    record = encode_record({RecordKind::key, 0, 0}, keys_[key_++]);
    return true;
  }
  if (environment_ == environments_.size()) {
    if (finished_) return false;
    finished_ = true;
    record = encode_record({RecordKind::state_end, 0, 0}, Nothing{});
    return true;
  }
  Environment& environment = environments_[environment_];
  if (commit_ == 0) {
    EnvironmentRecord body;
    body.name = environment.name;
    body.position = {environment.position.identity, environment.base_revision, environment.base_tag};
    body.created = environment.created;
    body.changed = environment.history.empty() ? environment.changed : environment.created;
    for (const SettingPtr& setting : settings_at(environment, environment.base_revision)) body.settings.push_back(*setting);
    record = encode_record({RecordKind::environment, 0, 0}, body);
  } else {
    const Commit& commit = *environment.history[commit_ - 1];
    CommitRecord body;
    body.environment = environment.name;
    body.position = {environment.position.identity, commit.revision, commit.tag};
    body.time = commit.time;
    body.admin = commit.admin;
    body.comment = commit.comment;
    for (const Change& change : commit.changes) {
      SettingChange& entry = body.changes.emplace_back();
      entry.name = change.name();
      if (change.after) entry.after = NewValue{change.after->type, change.after->value};
    }
    record = encode_record({RecordKind::commit, 0, 0}, body);
  }
  if (commit_++ == environment.history.size()) {
    environment = Environment{};
    commit_ = 0;
    ++environment_;
  }
  return true;
}

Difference compare_state(const Database& database, std::string_view name, const Position& theirs) {
  Difference result;
  const Environment* environment = database.find(name);
  if (environment == nullptr) {
    // An environment that was created later than all that is known here can not have been deleted here.
    const bool newer = theirs.identity.sequence > database.info().environment_counter;
    result.kind = newer ? Difference::Kind::behind : Difference::Kind::missing;
    return result;
  }
  const Position& ours = environment->position;
  result.target = ours;
  if (theirs == ours) {
    result.kind = Difference::Kind::current;
    return result;
  }
  if (theirs.identity != ours.identity) {
    result.kind = theirs.identity.sequence > ours.identity.sequence ? Difference::Kind::behind : Difference::Kind::complete;
    return result;
  }
  if (theirs.revision > ours.revision) {
    result.kind = Difference::Kind::behind;
    return result;
  }
  result.kind = Difference::Kind::complete;
  if (theirs.revision < environment->base_revision || theirs.revision == ours.revision) return result;
  const std::size_t known = static_cast<std::size_t>(theirs.revision - environment->base_revision);
  const std::uint64_t tag = known == 0 ? environment->base_tag : environment->history[known - 1]->tag;
  if (tag != theirs.tag) return result;
  std::set<std::string_view> names;
  std::uint64_t bytes = 0;
  for (std::size_t i = known; i < environment->history.size(); ++i) {
    for (const Change& change : environment->history[i]->changes) names.insert(change.name());
  }
  for (const std::string_view touched : names) {
    const SettingPtr now = find_setting(environment->settings, touched);
    if (now) {
      bytes += now->bytes();
      result.changes.push_back({nullptr, now});
    } else {
      auto gone = std::make_shared<Setting>();
      gone->name = std::string(touched);
      bytes += touched.size();
      result.changes.push_back({gone, nullptr});
    }
  }
  if (bytes > environment->bytes) {
    result.changes.clear();
    return result;
  }
  result.kind = Difference::Kind::changes;
  return result;
}

}  // namespace vitefa
