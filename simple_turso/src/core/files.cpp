#include "lanthorn/files.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <system_error>

namespace lanthorn {
namespace {

std::string reason(int error) { return std::generic_category().message(error); }

class Descriptor {
 public:
  explicit Descriptor(int fd) : fd_(fd) {}
  ~Descriptor() {
    if (fd_ >= 0) ::close(fd_);
  }
  Descriptor(const Descriptor&) = delete;
  Descriptor& operator=(const Descriptor&) = delete;
  int get() const { return fd_; }
  // The result of close is the last chance to hear of a failed write.
  bool close() {
    const int fd = fd_;
    fd_ = -1;
    return ::close(fd) == 0;
  }

 private:
  int fd_;
};

// Returns 0 or the error.
int write_all(int fd, std::string_view content) {
  while (!content.empty()) {
    const ssize_t count = ::write(fd, content.data(), std::min<std::size_t>(content.size(), std::size_t{1} << 30U));
    if (count < 0 && errno == EINTR) continue;
    if (count < 0) return errno;
    content.remove_prefix(static_cast<std::size_t>(count));
  }
  return 0;
}

bool ordinary(const std::string& path) {
  struct stat info {};
  return ::stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

}  // namespace

std::string read_file(const std::string& path, std::uint64_t limit) {
  const Descriptor file(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
  if (file.get() < 0) throw FileError(path + ": cannot be opened: " + reason(errno));
  struct stat info {};
  if (::fstat(file.get(), &info) != 0) throw FileError(path + ": cannot be read: " + reason(errno));
  if (S_ISDIR(info.st_mode)) throw FileError(path + ": is a folder");
  std::string content;
  if (S_ISREG(info.st_mode) && static_cast<std::uint64_t>(info.st_size) <= limit) content.reserve(static_cast<std::size_t>(info.st_size) + 1);
  std::array<char, 65536> buffer;
  while (true) {
    const ssize_t count = ::read(file.get(), buffer.data(), buffer.size());
    if (count < 0 && errno == EINTR) continue;
    if (count < 0) throw FileError(path + ": cannot be read: " + reason(errno));
    if (count == 0) return content;
    content.append(buffer.data(), static_cast<std::size_t>(count));
    if (content.size() > limit) throw FileError(path + ": has more than " + std::to_string(limit) + " bytes");
  }
}

void write_file(const std::string& path, std::string_view content) {
  struct stat info {};
  const bool exists = ::stat(path.c_str(), &info) == 0;
  if (exists && S_ISDIR(info.st_mode)) throw FileError(path + ": is a folder");
  if (exists && !S_ISREG(info.st_mode)) {
    Descriptor file(::open(path.c_str(), O_WRONLY | O_CLOEXEC));
    if (file.get() < 0) throw FileError(path + ": cannot be opened: " + reason(errno));
    if (const int error = write_all(file.get(), content)) throw FileError(path + ": cannot be written: " + reason(error));
    if (!file.close()) throw FileError(path + ": cannot be written: " + reason(errno));
    return;
  }
  // A link stays a link; the file that it leads to is replaced.
  std::string target = path;
  if (exists) {
    if (char* const real = ::realpath(path.c_str(), nullptr)) {
      target = real;
      std::free(real);
    }
  }
  // The system takes the umask off the mode; asking for the umask would change it for all threads for a moment.
  static std::atomic<unsigned> number{0};
  std::string temporary;
  int fd = -1;
  do {
    temporary = target + ".new-" + std::to_string(::getpid()) + "-" + std::to_string(number++);
    fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
  } while (fd < 0 && errno == EEXIST);
  Descriptor file(fd);
  if (file.get() < 0) throw FileError(path + ": cannot be created: " + reason(errno));
  int error = write_all(file.get(), content);
  if (error == 0 && exists && ::fchmod(file.get(), info.st_mode & 07777U) != 0) error = errno;
  if (error == 0 && ::fsync(file.get()) != 0 && errno != EINVAL) error = errno;
  if (!file.close() && error == 0) error = errno;
  if (error == 0 && ::rename(temporary.c_str(), target.c_str()) != 0) error = errno;
  if (error != 0) {
    ::unlink(temporary.c_str());
    throw FileError(path + ": cannot be written: " + reason(error));
  }
}

std::string tidy_name(const std::string& name) {
  if (name.empty()) throw FileError("the name of a file is empty");
  if (name.find('\0') != std::string::npos) throw FileError("the name of a file contains a zero byte");
  if (name.front() == '/') throw FileError(name + ": the name of a file must be relative");
  std::vector<std::string> parts;
  for (std::size_t begin = 0; begin <= name.size();) {
    const std::size_t end = std::min(name.find('/', begin), name.size());
    const std::string part = name.substr(begin, end - begin);
    if (part == "..") {
      if (parts.empty()) throw FileError(name + ": leads out of its folder");
      parts.pop_back();
    } else if (!part.empty() && part != ".") {
      parts.push_back(part);
    }
    begin = end + 1;
  }
  if (parts.empty()) throw FileError(name + ": is a folder");
  std::string result;
  for (const std::string& part : parts) result += (result.empty() ? "" : "/") + part;
  return result;
}

std::string folder_of(const std::string& path) {
  const std::size_t slash = path.rfind('/');
  if (slash == std::string::npos) return ".";
  return slash == 0 ? "/" : path.substr(0, slash);
}

void Finder::add(const std::string& folder) {
  if (std::find(folders_.begin(), folders_.end(), folder) == folders_.end()) folders_.push_back(folder);
}

std::string Finder::find(const std::string& name) const {
  const std::string tidy = tidy_name(name);
  for (const std::string& folder : folders_) {
    std::string path = folder.empty() || folder.back() == '/' ? folder + tidy : folder + "/" + tidy;
    if (ordinary(path)) return path;
  }
  return {};
}

}  // namespace lanthorn
