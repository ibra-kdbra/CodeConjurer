#include "system/file.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <system_error>
#include <vector>

#include "core/bytes.h"
#include "core/config.h"

namespace vitefa {
namespace {

[[noreturn]] void storage_error(const std::string& action, const std::string& path, int error) {
  throw StorageError("cannot " + action + " '" + path + "': " + error_text(error));
}

void sync_fd(int fd, const std::string& path) {
  while (::fsync(fd) != 0) {
    // Some file systems do not support this for directories.
    if (errno == EINVAL) return;
    if (errno != EINTR) storage_error("synchronise", path, errno);
  }
}

class DiskFile : public StoredFile {
 public:
  DiskFile(Fd fd, std::string path) : fd_(std::move(fd)), path_(std::move(path)) {}

  std::uint64_t size() override {
    struct stat info {};
    if (::fstat(fd_.get(), &info) != 0) storage_error("examine", path_, errno);
    return static_cast<std::uint64_t>(info.st_size);
  }
  std::string read(std::uint64_t offset, std::size_t length) override {
    std::string result(length, '\0');
    std::size_t done = 0;
    while (done < length) {
      const ssize_t count = ::pread(fd_.get(), result.data() + done, length - done, static_cast<off_t>(offset + done));
      if (count < 0 && errno == EINTR) continue;
      if (count < 0) storage_error("read", path_, errno);
      if (count == 0) break;
      done += static_cast<std::size_t>(count);
    }
    result.resize(done);
    return result;
  }
  void append(std::string_view bytes) override {
    if (::lseek(fd_.get(), 0, SEEK_END) < 0) storage_error("write", path_, errno);
    write_all(fd_.get(), bytes, path_);
  }
  void truncate(std::uint64_t size) override {
    while (::ftruncate(fd_.get(), static_cast<off_t>(size)) != 0) {
      if (errno != EINTR) storage_error("shorten", path_, errno);
    }
  }
  void sync() override { sync_fd(fd_.get(), path_); }

 private:
  Fd fd_;
  std::string path_;
};

}  // namespace

void Fd::reset() {
  if (fd_ >= 0) ::close(fd_);
  fd_ = -1;
}

std::string error_text(int error) { return std::generic_category().message(error); }

std::string random_bytes(std::size_t count) {
  std::string result(count, '\0');
  std::size_t done = 0;
  while (done < count) {
    const ssize_t got = ::getrandom(result.data() + done, count - done, 0);
    if (got < 0 && errno == EINTR) continue;
    if (got <= 0) throw Error(Status::refused, "the system gives no random numbers: " + error_text(errno));
    done += static_cast<std::size_t>(got);
  }
  return result;
}

std::uint64_t random_number() {
  std::uint64_t value = 0;
  decode(random_bytes(sizeof value), value);
  return value;
}

std::string read_all(int fd, const std::string& name, std::uint64_t limit, Status status) {
  std::string result;
  std::vector<char> buffer(std::size_t{1} << 16);
  while (true) {
    const ssize_t count = ::read(fd, buffer.data(), buffer.size());
    if (count < 0 && errno == EINTR) continue;
    if (count < 0) throw Error(status, "cannot read '" + name + "': " + error_text(errno));
    if (count == 0) return result;
    result.append(buffer.data(), static_cast<std::size_t>(count));
    if (result.size() > limit) throw Error(status, "'" + name + "' has more than " + std::to_string(limit) + " bytes");
  }
}

std::string read_file(const std::string& path, std::uint64_t limit, Status status) {
  const Fd fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
  if (!fd) throw Error(status, "cannot open '" + path + "': " + error_text(errno));
  return read_all(fd.get(), path, limit, status);
}

void write_all(int fd, std::string_view bytes, const std::string& name) {
  while (!bytes.empty()) {
    const ssize_t count = ::write(fd, bytes.data(), bytes.size());
    if (count < 0 && errno == EINTR) continue;
    if (count < 0) storage_error("write", name, errno);
    bytes.remove_prefix(static_cast<std::size_t>(count));
  }
}

void sync_parent(const std::string& path) {
  const std::size_t slash = path.rfind('/');
  const std::string parent = slash == std::string::npos ? "." : slash == 0 ? "/" : path.substr(0, slash);
  const Fd fd(::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!fd) storage_error("open", parent, errno);
  sync_fd(fd.get(), parent);
}

Fd replace_file(const std::string& path, std::string_view content, const FileOptions& options, const std::function<void(const Fd&)>& prepare) {
  const std::string temporary = path + "~new";
  if (::unlink(temporary.c_str()) != 0 && errno != ENOENT) storage_error("remove", temporary, errno);
  Fd fd(::open(temporary.c_str(), O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
  if (!fd) storage_error("create", temporary, errno);
  try {
    write_all(fd.get(), content, temporary);
    if (options.group != static_cast<gid_t>(-1) && ::fchown(fd.get(), static_cast<uid_t>(-1), options.group) != 0) {
      storage_error("set the group of", temporary, errno);
    }
    if (::fchmod(fd.get(), options.mode) != 0) storage_error("set the mode of", temporary, errno);
    if (options.sync) sync_fd(fd.get(), temporary);
    if (prepare) prepare(fd);
    if (::rename(temporary.c_str(), path.c_str()) != 0) storage_error("replace", path, errno);
  } catch (const StorageError&) {
    ::unlink(temporary.c_str());
    throw;
  }
  if (options.sync) sync_parent(path);
  return fd;
}

KeyFile read_key_file(const std::string& path) {
  const Fd fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
  if (!fd) throw Error(Status::usage, "cannot open key file '" + path + "': " + error_text(errno));
  struct stat info {};
  if (::fstat(fd.get(), &info) != 0) throw Error(Status::usage, "cannot examine key file '" + path + "': " + error_text(errno));
  if ((info.st_mode & 077) != 0) {
    throw Error(Status::usage, "key file '" + path + "' can be read by other users; correct this with: chmod 600 '" + path + "'");
  }
  return parse_key_file(read_all(fd.get(), path, 4096, Status::usage), path);
}

Fd lock_file(const std::string& path) {
  Fd fd(::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600));
  if (!fd) throw Error(Status::refused, "cannot open '" + path + "': " + error_text(errno));
  struct stat info {};
  if (::fstat(fd.get(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_uid != ::geteuid()) {
    throw Error(Status::refused, "'" + path + "' belongs to another user or is not a regular file");
  }
  while (::flock(fd.get(), LOCK_EX | LOCK_NB) != 0) {
    if (errno == EWOULDBLOCK) return Fd();
    if (errno != EINTR) throw Error(Status::refused, "cannot lock '" + path + "': " + error_text(errno));
  }
  return fd;
}

std::unique_ptr<StoredFile> DiskDirectory::open(const std::string& name) {
  Fd fd(::open(path(name).c_str(), O_RDWR | O_CLOEXEC));
  if (!fd && errno == ENOENT) return nullptr;
  if (!fd) storage_error("open", path(name), errno);
  return std::make_unique<DiskFile>(std::move(fd), path(name));
}

std::unique_ptr<StoredFile> DiskDirectory::create(const std::string& name) {
  Fd fd(::open(path(name).c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
  if (!fd) storage_error("create", path(name), errno);
  return std::make_unique<DiskFile>(std::move(fd), path(name));
}

void DiskDirectory::rename(const std::string& from, const std::string& to) {
  if (::rename(path(from).c_str(), path(to).c_str()) != 0) storage_error("replace", path(to), errno);
}

void DiskDirectory::remove(const std::string& name) {
  if (::unlink(path(name).c_str()) != 0 && errno != ENOENT) storage_error("remove", path(name), errno);
}

void DiskDirectory::sync() {
  const Fd fd(::open(path_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!fd) storage_error("open", path_, errno);
  sync_fd(fd.get(), path_);
}

}  // namespace vitefa
