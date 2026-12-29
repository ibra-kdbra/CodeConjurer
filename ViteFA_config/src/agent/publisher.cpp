#include "agent/publisher.h"

#include <fcntl.h>
#include <grp.h>
#include <linux/futex.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>
#include <climits>
#include <cstring>
#include <ctime>
#include <vector>

#include "core/limits.h"
#include "core/text.h"

namespace vitefa {
namespace {

constexpr std::uint64_t kLargestImage = std::uint64_t{3} << 30;

std::int64_t boottime() {
  timespec now{};
  ::clock_gettime(CLOCK_BOOTTIME, &now);
  return std::int64_t{now.tv_sec} * 1000 + now.tv_nsec / 1000000;
}

gid_t find_group(const std::string& name) {
  if (const auto number = parse_unsigned(name); number && *number < UINT32_MAX) return static_cast<gid_t>(*number);
  group entry{};
  group* found = nullptr;
  std::vector<char> buffer(std::size_t{1} << 16);
  if (::getgrnam_r(name.c_str(), &entry, buffer.data(), buffer.size(), &found) != 0 || found == nullptr) {
    throw Error(Status::refused, "shm_group: there is no group '" + printable(name) + "'");
  }
  return entry.gr_gid;
}

bool take_over(const ImageView& view, std::string_view environment, Position& position, SettingSet& settings) {
  if (view.environment() != environment || !view.body_intact()) return false;
  SettingSet result;
  for (std::size_t i = 0; i < view.count(); ++i) {
    const auto item = view.at(i);
    if (!item) return false;
    auto setting = std::make_shared<Setting>();
    setting->name = std::string(item->name);
    setting->value = std::string(item->value);
    setting->type = item->type;
    setting->revision = item->revision;
    result.insert(result.end(), std::move(setting));
  }
  position = view.position();
  settings = std::move(result);
  return true;
}

}  // namespace

Publisher::Publisher(std::string path, std::uint32_t mode, const std::string& group, Clock& clock) : path_(std::move(path)), clock_(clock) {
  options_.mode = static_cast<mode_t>(mode);
  options_.sync = false;  // it does not survive a restart of the machine anyway
  if (!group.empty()) options_.group = find_group(group);
  lock_ = lock_file(path_ + "~lock");
  if (!lock_) throw Error(Status::refused, "shared memory file '" + path_ + "' is in use by another agent");
  const Fd file = open_own_file(path_);
  if (!file) return;
  struct stat info {};
  ::fstat(file.get(), &info);
  const auto size = static_cast<std::size_t>(info.st_size);
  // Readers of a damaged file are told to look for the next one, as long as the header is there at all.
  if (size < sizeof(ImageHeader)) return;
  live_ = map(file, size);
  mapped_ = size;
}

Publisher::~Publisher() {
  if (live_ != nullptr) ::munmap(live_, mapped_);
}

ImageHeader* Publisher::map(const Fd& file, std::size_t size) const {
  void* memory = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, file.get(), 0);
  if (memory == MAP_FAILED) throw StorageError("cannot map '" + path_ + "': " + error_text(errno));
  return static_cast<ImageHeader*>(memory);
}

bool Publisher::restore(std::string_view environment, Position& position, SettingSet& settings) const {
  ImageView view;
  return live_ != nullptr && view.open(live_, mapped_).empty() && take_over(view, environment, position, settings);
}

void Publisher::publish(const std::string& image) {
  // Written with write() and not through the mapping: a full /dev/shm is an error message then and not a signal.
  ImageHeader* const old = live_;
  ImageHeader* next = nullptr;
  // The mark comes first. If the agent dies between mark and rename, readers look for a new file, find the old one
  // and go on with it. In the other order they would never learn of the new one.
  if (old != nullptr) store(old->superseded, 1);
  try {
    // Mapped before it takes over the name: what readers find must be a file that can be marked at the next change.
    replace_file(path_, image, options_, [&](const Fd& file) { next = map(file, image.size()); });
  } catch (const StorageError&) {
    if (next != nullptr) ::munmap(next, image.size());
    if (old != nullptr) store(old->superseded, 0);
    throw;
  }
  if (old != nullptr) {
    __atomic_fetch_add(&old->wake, 1, __ATOMIC_ACQ_REL);
    ::syscall(SYS_futex, &old->wake, FUTEX_WAKE, INT_MAX, nullptr, nullptr, 0);
    ::munmap(old, mapped_);
  }
  live_ = next;
  mapped_ = image.size();
}

ImageContact Publisher::contact() const {
  if (live_ == nullptr) return {};
  return {load(live_->contact), load(live_->contact_boottime), load(live_->connected) != 0};
}

void Publisher::set_contact() {
  if (live_ == nullptr) return;
  store(live_->contact, clock_.wall());
  store(live_->contact_boottime, boottime());
}

void Publisher::set_connected(bool connected) {
  if (live_ != nullptr) store(live_->connected, connected ? 1 : 0);
}

Fd open_own_file(const std::string& path) {
  Fd file(::open(path.c_str(), O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
  if (!file) {
    if (errno == ENOENT) return file;
    throw Error(Status::refused, "cannot open '" + path + "': " + error_text(errno));
  }
  struct stat info {};
  if (::fstat(file.get(), &info) != 0 || !S_ISREG(info.st_mode)) throw Error(Status::refused, "'" + path + "' is not a regular file");
  if (info.st_uid != ::geteuid()) throw Error(Status::refused, "'" + path + "' belongs to another user; it is not touched");
  char magic[8] = {};
  const ssize_t count = ::pread(file.get(), magic, sizeof magic, 0);
  if (count > 0 && (count != sizeof magic || std::memcmp(magic, "VFAimage", sizeof magic) != 0)) {
    throw Error(Status::refused, "'" + path + "' exists and is not a file of a vitefa agent; it is not touched");
  }
  return file;
}

bool read_image(const std::string& path, std::string_view environment, Position& position, SettingSet& settings, ImageContact& contact) {
  std::string content;
  try {
    content = read_file(path, kLargestImage, Status::refused);
  } catch (const Error&) {
    return false;
  }
  std::vector<std::uint64_t> aligned(content.size() / 8 + 1);
  std::memcpy(aligned.data(), content.data(), content.size());
  ImageView view;
  if (!view.open(aligned.data(), content.size()).empty() || !take_over(view, environment, position, settings)) return false;
  contact.contact = load(view.header().contact);
  return true;
}

}  // namespace vitefa
