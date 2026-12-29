#pragma once

#include <sys/types.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "core/error.h"
#include "core/storage.h"

namespace vitefa {

class Fd {
 public:
  Fd() = default;
  explicit Fd(int fd) : fd_(fd) {}
  Fd(Fd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
  Fd& operator=(Fd&& other) noexcept {
    if (this != &other) {
      reset();
      fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
  }
  ~Fd() { reset(); }
  int get() const { return fd_; }
  explicit operator bool() const { return fd_ >= 0; }
  void reset();

 private:
  int fd_ = -1;
};

std::string error_text(int error);  // strerror without its static buffer
std::uint64_t random_number();       // from the system, throws Error if that fails
std::string random_bytes(std::size_t count);

// Throws Error(status) with the path and the reason.
std::string read_file(const std::string& path, std::uint64_t limit, Status status);
std::string read_all(int fd, const std::string& name, std::uint64_t limit, Status status);

// Throws StorageError.
void write_all(int fd, std::string_view bytes, const std::string& name);
void sync_parent(const std::string& path);

// Gives the path a new content in one step: a reader sees the old file or the complete new one. Meanwhile there is a
// second file with "~new" at the end of the name, which is not possible at the end of the name of an environment.
// `prepare` gets the complete file before it takes over the path, and can prevent that with a StorageError.
struct FileOptions {
  mode_t mode = 0644;
  gid_t group = static_cast<gid_t>(-1);
  bool sync = true;
};
Fd replace_file(const std::string& path, std::string_view content, const FileOptions& options,
                const std::function<void(const Fd&)>& prepare = {});

// Reads a key file and refuses it if other users can read it.
struct KeyFile;
KeyFile read_key_file(const std::string& path);

// A lock that disappears with the process. Empty if another process holds it.
Fd lock_file(const std::string& path);

class DiskDirectory : public Directory {
 public:
  explicit DiskDirectory(std::string path) : path_(std::move(path)) {}
  std::unique_ptr<StoredFile> open(const std::string& name) override;
  std::unique_ptr<StoredFile> create(const std::string& name) override;
  void rename(const std::string& from, const std::string& to) override;
  void remove(const std::string& name) override;
  void sync() override;
  std::string path(const std::string& name) const override { return path_ + "/" + name; }

 private:
  std::string path_;
};

}  // namespace vitefa
