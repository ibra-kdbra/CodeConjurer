// C++ form of <vitefa/reader.h>, C++17, header only.
#pragma once

#include <vitefa/reader.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace vitefa {

class ReadError : public std::runtime_error {
 public:
  explicit ReadError(vitefa_result result) : std::runtime_error(vitefa_last_error()), result_(result) {}
  vitefa_result result() const { return result_; }

 private:
  vitefa_result result_;
};

struct ReadValue {
  std::string text;
  vitefa_type type = VITEFA_STRING;
  std::uint64_t revision = 0;
};

// One revision of all settings. The texts stay valid as long as a copy of the snapshot exists.
class ReadSnapshot {
 public:
  explicit ReadSnapshot(vitefa_snapshot* raw) : raw_(raw, vitefa_snapshot_release) {}

  std::uint64_t revision() const { return vitefa_snapshot_revision(raw_.get()); }
  std::size_t size() const { return vitefa_snapshot_count(raw_.get()); }
  std::optional<std::string_view> get(const std::string& name) const {
    vitefa_value value;
    const vitefa_result result = vitefa_snapshot_get(raw_.get(), name.c_str(), &value);
    if (result == VITEFA_NOT_FOUND) return std::nullopt;
    if (result != VITEFA_OK) throw ReadError(result);
    return std::string_view(value.text, value.length);
  }
  // Calls visit(std::string_view name, const vitefa_value& value) for each setting.
  template <class Visit>
  void for_each(Visit&& visit) const {
    for (std::size_t i = 0; i < size(); ++i) {
      const char* name = nullptr;
      vitefa_value value;
      const vitefa_result result = vitefa_snapshot_at(raw_.get(), i, &name, &value);
      if (result != VITEFA_OK) throw ReadError(result);
      visit(std::string_view(name), value);
    }
  }

 private:
  std::shared_ptr<vitefa_snapshot> raw_;
};

class Reader {
 public:
  // The settings of an environment in the usual place.
  explicit Reader(const std::string& environment) { check(open(vitefa_open, environment)); }
  static Reader from_file(const std::string& path) {
    Reader reader;
    check(reader.open(vitefa_open_file, path));
    return reader;
  }

  // Empty if the setting does not exist. Throws ReadError if the shared memory can not be read.
  std::optional<ReadValue> find(const std::string& name) const {
    ReadValue result;
    result.text.resize(255);
    while (true) {
      vitefa_value value;
      const vitefa_result status = vitefa_get(raw_.get(), name.c_str(), result.text.data(), result.text.size() + 1, &value);
      if (status == VITEFA_NOT_FOUND) return std::nullopt;
      if (status == VITEFA_NO_FIT) {
        result.text.resize(value.length);
        continue;
      }
      check(status);
      result.text.resize(value.length);
      result.type = value.type;
      result.revision = value.revision;
      return result;
    }
  }
  std::string get(const std::string& name, const std::string& fallback) const {
    auto value = find(name);
    return value ? std::move(value->text) : fallback;
  }

  // The default value if the setting is missing, unreadable or has another form. `result` tells which.
  std::int64_t get_int(const std::string& name, std::int64_t fallback, vitefa_result* result = nullptr) const {
    std::int64_t value = fallback;
    keep(result, vitefa_get_int(raw_.get(), name.c_str(), fallback, &value));
    return value;
  }
  double get_double(const std::string& name, double fallback, vitefa_result* result = nullptr) const {
    double value = fallback;
    keep(result, vitefa_get_double(raw_.get(), name.c_str(), fallback, &value));
    return value;
  }
  bool get_bool(const std::string& name, bool fallback, vitefa_result* result = nullptr) const {
    int value = 0;
    keep(result, vitefa_get_bool(raw_.get(), name.c_str(), fallback ? 1 : 0, &value));
    return value != 0;
  }

  ReadSnapshot snapshot() const {
    vitefa_snapshot* raw = nullptr;
    check(vitefa_snapshot_take(raw_.get(), &raw));
    return ReadSnapshot(raw);
  }
  bool changed_since(std::uint64_t revision) const { return vitefa_changed_since(raw_.get(), revision) != 0; }
  // False if the time is over and the revision is still the same. A negative time waits without limit.
  bool wait(std::uint64_t revision, std::chrono::milliseconds time) const {
    if (time.count() < 0) time = std::chrono::milliseconds(-1);
    while (true) {
      const auto part = std::min(time, std::chrono::milliseconds(INT_MAX));  // more does not fit into the C function
      const vitefa_result result = vitefa_wait(raw_.get(), revision, static_cast<int>(part.count()));
      if (result != VITEFA_TIMEOUT) {
        check(result);
        return true;
      }
      time -= part;
      if (time.count() <= 0) return false;
    }
  }
  vitefa_state state() const {
    vitefa_state state;
    check(vitefa_get_state(raw_.get(), &state));
    return state;
  }

 private:
  Reader() = default;
  template <class Open>
  vitefa_result open(Open open, const std::string& what) {
    vitefa_reader* raw = nullptr;
    const vitefa_result result = open(what.c_str(), &raw);
    if (result == VITEFA_OK) raw_.reset(raw, vitefa_close);
    return result;
  }
  static void check(vitefa_result result) {
    if (result != VITEFA_OK) throw ReadError(result);
  }
  static void keep(vitefa_result* target, vitefa_result result) {
    if (target) *target = result;
  }

  std::shared_ptr<vitefa_reader> raw_;
};

}  // namespace vitefa
