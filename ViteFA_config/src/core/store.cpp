#include "core/store.h"

#include <algorithm>
#include <stdexcept>

#include "core/bytes.h"
#include "core/limits.h"
#include "core/text.h"

namespace vitefa {
namespace {

// File: 16 bytes of header, then records. Each record is
//     length (4)  checksum of the length (4)  content  checksum of the content (4)  end mark (4)
// The length has its own checksum, because a wrong length would look like a record that was cut off, and everything
// after it would be dropped as if it had never been confirmed.
constexpr std::string_view kMagic{"vitefa\0S", 8};
constexpr std::uint32_t kFormat = 1;
constexpr std::uint32_t kLengthSalt = 0x5641F1E5;
constexpr std::uint32_t kEndMark = 0x0A646E65;  // "end\n"
constexpr std::size_t kHeaderSize = 16;
constexpr std::size_t kFrameSize = 8;
constexpr std::uint64_t kSmallFile = std::uint64_t{4} << 20;
constexpr std::uint64_t kRecentBytes = std::uint64_t{8} << 20;
constexpr std::size_t kRecentCount = 20000;

std::string number(std::uint32_t value) { return encode(value); }

std::uint32_t number_at(const std::string& bytes, std::size_t offset) {
  std::uint32_t value = 0;
  decode(std::string_view(bytes).substr(offset, 4), value);
  return value;
}

std::string file_header() {
  std::string header(kMagic);
  header += number(kFormat);
  return header + number(crc32(header));
}

std::string frame(std::string_view record) {
  const std::string length = number(static_cast<std::uint32_t>(record.size()));
  std::string result;
  result.reserve(record.size() + 2 * kFrameSize);
  result += length;
  result += number(crc32(length, kLengthSalt));
  result += record;
  result += number(crc32(record));
  result += number(kEndMark);
  return result;
}

bool all_zero(const std::string& bytes) {
  return std::all_of(bytes.begin(), bytes.end(), [](char c) { return c == 0; });
}

bool rest_is_zero(StoredFile& file, std::uint64_t offset, std::uint64_t size) {
  while (offset < size) {
    const std::string part = file.read(offset, std::size_t{1} << 16);
    if (part.empty() || !all_zero(part)) return false;
    offset += part.size();
  }
  return true;
}

[[noreturn]] void refuse(const std::string& path, std::uint64_t position, const std::string& text) {
  throw Error(Status::refused, "store '" + path + "' is damaged at byte " + std::to_string(position) + ": " + text);
}

// Calls `use` for each complete record and returns the size of the intact part of the file.
std::uint64_t read_records(StoredFile& file, const std::string& path, const std::function<void(const std::string&)>& use) {
  const std::uint64_t size = file.size();
  const std::string header = file.read(0, kHeaderSize);
  if (header.size() < kHeaderSize || std::string_view(header).substr(0, 8) != kMagic) refuse(path, 0, "this is not a vitefa store");
  if (number_at(header, 12) != crc32(std::string_view(header).substr(0, 12))) refuse(path, 8, "wrong checksum of the header");
  if (number_at(header, 8) != kFormat) {
    throw Error(Status::refused, "store '" + path + "' has format " + std::to_string(number_at(header, 8)) + ", this program knows format " +
                                     std::to_string(kFormat));
  }
  std::uint64_t offset = kHeaderSize;
  while (offset < size) {
    const std::string start = file.read(offset, kFrameSize);
    if (start.size() < kFrameSize) break;
    const std::uint64_t length = number_at(start, 0);
    if (number_at(start, 4) != crc32(std::string_view(start).substr(0, 4), kLengthSalt)) {
      // Some file systems extend a file with zeros before the content arrives. One damaged byte in a confirmed record
      // can not look like this, because what follows the length is never all zero.
      if (rest_is_zero(file, offset + kFrameSize, size)) break;
      refuse(path, offset, "wrong checksum of a length");
    }
    if (size - offset - kFrameSize < length + kFrameSize) break;
    const std::string record = file.read(offset + kFrameSize, static_cast<std::size_t>(length));
    const std::string end = file.read(offset + kFrameSize + length, kFrameSize);
    const std::uint64_t next = offset + 2 * kFrameSize + length;
    if (next == size && all_zero(end)) break;
    if (record.size() != length || end.size() != kFrameSize || number_at(end, 0) != crc32(record) || number_at(end, 4) != kEndMark) {
      refuse(path, offset, "wrong checksum of a record of " + std::to_string(length) + " bytes");
    }
    try {
      use(record);
    } catch (const std::invalid_argument& problem) {
      refuse(path, offset, problem.what());
    }
    offset = next;
  }
  return offset;
}

Error not_stored(const StorageError& problem) {
  return Error(Status::refused, std::string("the change can not be stored: ") + problem.what());
}

}  // namespace

bool Store::exists(Directory& directory) { return directory.open(kFile) != nullptr; }

void Store::create(Directory& directory, const StoreInfo& info, const std::vector<Key>& keys) {
  Database empty{Rules{}};
  empty.apply(encode_record({RecordKind::store, 0, 0}, info));
  for (const Key& key : keys) empty.apply(encode_record({RecordKind::key, 0, 0}, key));
  empty.apply(encode_record({RecordKind::state_end, 0, 0}, Nothing{}));
  const auto file = directory.create(kNewFile);
  file->append(file_header());
  SnapshotSource source(empty);
  std::string record;
  while (source.next(record)) file->append(frame(record));
  file->sync();
  directory.rename(kNewFile, kFile);
  directory.sync();
}

Store::Store(Directory& directory, Rules rules, Random random)
    : directory_(directory), random_(std::move(random)), database_(std::make_unique<Database>(rules)) {
  load();
}

void Store::load() {
  const std::string path = directory_.path(kFile);
  try {
    file_ = directory_.open(kFile);
    if (!file_) throw Error(Status::refused, "there is no store at '" + path + "'");
    directory_.remove(kNewFile);  // left behind by an interrupted rewrite
    good_size_ = read_records(*file_, path, [&](const std::string& record) {
      const std::uint64_t before = database_->info().sequence;
      const bool numbered = database_->complete();
      database_->apply(record);
      if (numbered && database_->info().sequence != before) remember(record);
    });
    if (!database_->complete()) refuse(path, good_size_, "the state at the start is not complete");
    if (good_size_ < file_->size()) {
      warnings_.push_back("store '" + path + "': " + std::to_string(file_->size() - good_size_) + " bytes of an incomplete record at byte " +
                          std::to_string(good_size_) + " are dropped");
      file_->truncate(good_size_);
      file_->sync();
    }
  } catch (const StorageError& problem) {
    throw Error(Status::refused, problem.what());
  }
  compact_at_ = kSmallFile + 2 * database_->live_bytes();
}

void Store::remember(std::string record) {
  recent_bytes_ += record.size();
  recent_.push_back({database_->info().sequence, database_->info().tag, std::make_shared<const std::string>(std::move(record))});
  while (recent_.size() > 1 && (recent_bytes_ > kRecentBytes || recent_.size() > kRecentCount)) {
    recent_bytes_ -= recent_.front().record->size();
    recent_.pop_front();
  }
}

RecordHead Store::next_head(RecordKind kind) { return {kind, database_->info().sequence + 1, random_()}; }

void Store::append(std::string record) {
  if (record.size() > UINT32_MAX / 2) throw Error(Status::refused, "the change is too large");
  RecordHead head;
  Decoder decoder(record);
  decoder(head);
  if (!decoder.ok() || head.sequence == 0) throw std::invalid_argument("a change without a number");
  database_->verify(record);  // a record from another server that does not fit must never reach the file
  try {
    if (directory_dirty_) {
      directory_.sync();
      directory_dirty_ = false;
    }
    if (tail_dirty_) {
      file_->truncate(good_size_);
      file_->sync();
      tail_dirty_ = false;
    }
    tail_dirty_ = true;
    const std::string bytes = frame(record);
    file_->append(bytes);
    file_->sync();
    good_size_ += bytes.size();
    tail_dirty_ = false;
  } catch (const StorageError& problem) {
    try {
      if (tail_dirty_) {
        file_->truncate(good_size_);
        file_->sync();
        tail_dirty_ = false;
      }
    } catch (const StorageError&) {
      // The next change tries again before it writes anything.
    }
    throw not_stored(problem);
  }
  const Database::Touched touched = database_->apply(record);
  remember(std::move(record));
  compact_if_worthwhile();
  if (observer_) observer_(touched);
}

void Store::compact_if_worthwhile() {
  if (good_size_ < compact_at_) return;
  try {
    compact();
  } catch (const Error&) {
    // The long file is as good as the short one. Another attempt follows when it has grown further.
    compact_at_ = good_size_ + kSmallFile;
  }
}

void Store::compact() { rewrite(SnapshotSource(*database_)); }

void Store::rewrite(SnapshotSource source) {
  try {
    auto file = directory_.create(kNewFile);
    std::uint64_t size = kHeaderSize;
    file->append(file_header());
    std::string record;
    while (source.next(record)) {
      const std::string bytes = frame(record);
      file->append(bytes);
      size += bytes.size();
    }
    file->sync();
    directory_.rename(kNewFile, kFile);
    file_ = std::move(file);
    good_size_ = size;
    tail_dirty_ = false;
    directory_dirty_ = true;
  } catch (const StorageError& problem) {
    try {
      directory_.remove(kNewFile);
    } catch (const StorageError&) {
      // It is removed at the next start.
    }
    throw Error(Status::refused, problem.what());
  }
  compact_at_ = kSmallFile + 2 * std::max(good_size_, database_->live_bytes());
  try {
    directory_.sync();
    directory_dirty_ = false;
  } catch (const StorageError&) {
    // append() does not confirm anything before this has worked.
  }
}

void Store::add_environment(const std::string& name, std::int64_t now) {
  const std::string problem = check_environment_name(name);
  if (!problem.empty()) throw Error(Status::usage, problem);
  if (database_->find(name) != nullptr) throw Error(Status::refused, "environment '" + name + "' exists already");
  if (database_->environments().size() >= kMaxEnvironments) {
    throw Error(Status::refused, "there are " + std::to_string(kMaxEnvironments) + " environments already, more are not allowed");
  }
  EnvironmentRecord body;
  body.name = name;
  body.position.identity = {database_->info().environment_counter + 1, random_()};
  body.position.tag = random_();
  body.created = now;
  body.changed = now;
  append(encode_record(next_head(RecordKind::environment), body));
}

void Store::remove_environment(const std::string& name, bool force) {
  const Environment& environment = database_->require(name);
  if (!environment.settings.empty() && !force) {
    throw Error(Status::refused, "environment '" + name + "' has " + std::to_string(environment.settings.size()) +
                                     " settings; use --force to delete them too");
  }
  append(encode_record(next_head(RecordKind::environment_removed), EnvironmentRemovedRecord{name, environment.position.identity}));
}

ChangeResult Store::change(const std::string& name, const std::vector<Edit>& edits, bool prune, std::int64_t now,
                           const std::string& admin, const std::string& comment) {
  const Environment& environment = database_->require(name);
  return commit_changes(environment, database_->plan_changes(environment, edits, prune, now, admin), now, admin, comment);
}

ChangeResult Store::rollback(const std::string& name, std::uint64_t revision, std::int64_t now, const std::string& admin,
                             const std::string& comment) {
  const Environment& environment = database_->require(name);
  return commit_changes(environment, database_->plan_rollback(environment, revision, now, admin), now, admin,
                        comment.empty() ? "rollback to revision " + std::to_string(revision) : comment);
}

ChangeResult Store::commit_changes(const Environment& environment, std::vector<Change> changes, std::int64_t now,
                                   const std::string& admin, const std::string& comment) {
  const std::string problem = check_plain_text("comment", comment, kMaxComment);
  if (!problem.empty()) throw Error(Status::usage, problem);
  ChangeResult result{environment.position.revision, std::move(changes)};
  if (result.changes.empty()) return result;
  const RecordHead head = next_head(RecordKind::commit);
  CommitRecord body;
  body.environment = environment.name;
  body.position = {environment.position.identity, environment.position.revision + 1, head.tag};
  body.time = now;
  body.admin = admin;
  body.comment = comment;
  for (const Change& change : result.changes) {
    SettingChange& entry = body.changes.emplace_back();
    entry.name = change.name();
    if (change.after) entry.after = NewValue{change.after->type, change.after->value};
  }
  append(encode_record(head, body));
  ++result.revision;
  return result;
}

void Store::add_key(const Key& key) {
  const std::string problem = check_key_name(key.name);
  if (!problem.empty()) throw Error(Status::usage, problem);
  if (key.secret.size() < kMinSecret || key.secret.size() > kMaxSecret) {
    throw Error(Status::usage, "the secret of key '" + key.name + "' has a wrong length");
  }
  if (!key.environments.empty() && (key.role == Role::admin || key.role == Role::follower)) {
    throw Error(Status::usage, std::string("a key with the role '") + role_name(key.role) + "' can not be limited to environments");
  }
  if (database_->find_key(key.name) != nullptr) throw Error(Status::refused, "key '" + key.name + "' exists already");
  if (database_->keys().size() >= kMaxKeys) throw Error(Status::refused, "there are too many keys");
  for (const std::string& name : key.environments) database_->require(name);
  append(encode_record(next_head(RecordKind::key), key));
}

void Store::remove_key(const std::string& name) {
  const Key* key = database_->find_key(name);
  if (key == nullptr) throw Error(Status::missing, "key '" + printable(name) + "' does not exist");
  if (key->role == Role::admin) {
    const auto& keys = database_->keys();
    const auto admins = std::count_if(keys.begin(), keys.end(), [](const auto& entry) { return entry.second.role == Role::admin; });
    if (admins == 1) throw Error(Status::refused, "key '" + name + "' is the last one with the role 'admin'");
  }
  append(encode_record(next_head(RecordKind::key_removed), KeyRemovedRecord{name}));
}

void Store::begin_replacement() {
  drop_replacement();
  try {
    replacement_file_ = directory_.create(kNewFile);
    replacement_file_->append(file_header());
  } catch (const StorageError& problem) {
    throw not_stored(problem);
  }
  replacement_ = std::make_unique<Database>(database_->rules());
}

void Store::add_to_replacement(std::string_view record) {
  if (!replacement_) throw std::logic_error("no replacement was started");
  Decoder decoder(record);
  RecordHead head;
  decoder(head);
  if (!decoder.ok() || head.sequence != 0) throw std::invalid_argument("a record of a state has a number");
  std::string own;
  if (head.kind == RecordKind::store) {
    StoreInfo info;
    decoder(info);
    if (!decoder.complete()) throw std::invalid_argument("a record can not be decoded");
    // The copy belongs to the same installation, but keeps its own name and role.
    info.role = database_->info().role;
    info.server_name = database_->info().server_name;
    own = encode_record(head, info);
    record = own;
  }
  replacement_->apply(record);
  try {
    replacement_file_->append(frame(record));
  } catch (const StorageError& problem) {
    throw not_stored(problem);
  }
}

void Store::finish_replacement() {
  if (!replacement_) throw std::logic_error("no replacement was started");
  if (!replacement_->complete()) throw std::invalid_argument("the state is not complete");
  try {
    replacement_file_->sync();
    directory_.rename(kNewFile, kFile);
  } catch (const StorageError& problem) {
    throw not_stored(problem);
  }
  file_ = std::move(replacement_file_);
  good_size_ = file_->size();
  tail_dirty_ = false;
  directory_dirty_ = true;
  database_ = std::move(replacement_);
  recent_.clear();
  recent_bytes_ = 0;
  compact_at_ = kSmallFile + 2 * std::max(good_size_, database_->live_bytes());
  if (observer_) observer_({});
}

void Store::drop_replacement() {
  replacement_.reset();
  replacement_file_.reset();
}

void Store::promote() {
  if (database_->info().role == ServerRole::primary) throw Error(Status::refused, "this is the store of a primary already");
  if (database_->info().sequence == 0 && database_->keys().empty()) {
    throw Error(Status::refused, "this follower has never received anything from its primary");
  }
  SnapshotSource source(*database_);
  StoreInfo info = database_->info();
  info.role = ServerRole::primary;
  source.set_info(info);
  rewrite(std::move(source));
  if (directory_dirty_) throw Error(Status::refused, "the changed store can not be made durable");
}

}  // namespace vitefa
