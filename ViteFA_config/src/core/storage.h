#pragma once

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace vitefa {

class StorageError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The few file operations that a store needs. Tests replace them to simulate full disks and power failures.
// Every function that can fail throws StorageError.
class StoredFile {
 public:
  virtual ~StoredFile() = default;
  virtual std::uint64_t size() = 0;
  virtual std::string read(std::uint64_t offset, std::size_t length) = 0;  // shorter only at the end of the file
  virtual void append(std::string_view bytes) = 0;
  virtual void truncate(std::uint64_t size) = 0;
  virtual void sync() = 0;
};

class Directory {
 public:
  virtual ~Directory() = default;
  virtual std::unique_ptr<StoredFile> open(const std::string& name) = 0;    // null if it does not exist
  virtual std::unique_ptr<StoredFile> create(const std::string& name) = 0;  // replaces an existing file
  virtual void rename(const std::string& from, const std::string& to) = 0;
  virtual void remove(const std::string& name) = 0;  // no error if it does not exist
  virtual void sync() = 0;
  virtual std::string path(const std::string& name) const = 0;  // for messages
};

}  // namespace vitefa
