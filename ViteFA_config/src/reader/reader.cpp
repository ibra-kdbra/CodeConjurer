#include "vitefa/reader.h"

#include <fcntl.h>
#include <linux/futex.h>
#include <pthread.h>
#include <pwd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <climits>
#include <cstring>
#include <ctime>
#include <memory>
#include <mutex>
#include <new>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "core/image.h"

namespace {

using vitefa::ImageView;

thread_local std::string last_error;

vitefa_result fail(vitefa_result result, std::string_view text) {
  try {
    last_error = text;
  } catch (const std::bad_alloc&) {
    last_error.clear();
  }
  return result;
}

struct Problem {
  vitefa_result result;
  std::string text;
};

// Can users other than root and the owner of the directory put a file there, as they can in /dev/shm?
bool open_to_others(const std::string& path) {
  const std::size_t slash = path.rfind('/');
  const std::string parent = slash == std::string::npos ? "." : slash == 0 ? "/" : path.substr(0, slash);
  struct stat info {};
  return ::stat(parent.c_str(), &info) != 0 || (info.st_mode & 022) != 0;
}

// The user that the installed services have.
bool is_service_user(uid_t user) {
  std::vector<char> buffer(std::size_t{1} << 14);
  passwd entry{};
  passwd* found = nullptr;
  return ::getpwnam_r("vitefa", &entry, buffer.data(), buffer.size(), &found) == 0 && found != nullptr && found->pw_uid == user;
}

// A mapped file. It stays mapped until the last snapshot and the reader have let go of it.
class Image {
 public:
  // Programs believe the settings, so in a directory for everybody the name alone proves nothing: whoever is first
  // could put any settings there. `before` is the file that was accepted under this name earlier.
  explicit Image(const std::string& path, const Image* before = nullptr) {
    const bool shared = open_to_others(path);
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | (shared ? O_NOFOLLOW : 0));
    if (fd < 0 && errno == ELOOP && shared) throw Problem{VITEFA_UNREADABLE, "'" + path + "' is a link in a directory where every user can put one"};
    if (fd < 0) throw Problem{VITEFA_UNREADABLE, "cannot open '" + path + "': " + std::strerror(errno)};
    struct stat info {};
    const bool known = ::fstat(fd, &info) == 0;
    void* memory = MAP_FAILED;
    std::string problem;
    if (!known) {
      problem = std::strerror(errno);
    } else if (!S_ISREG(info.st_mode)) {
      problem = "this is not a regular file";
    } else if (shared && (info.st_mode & S_IWOTH) != 0) {
      problem = "every user can write it";
    } else if (shared && info.st_uid != 0 && info.st_uid != ::geteuid() && !(before != nullptr && before->owner_ == info.st_uid) &&
               !is_service_user(info.st_uid)) {
      problem = "it belongs to user " + std::to_string(info.st_uid) + ", not to root, 'vitefa' or the user of this program";
    } else if (info.st_size < static_cast<off_t>(sizeof(vitefa::ImageHeader))) {
      problem = "the file is too short";
    } else {
      size_ = static_cast<std::size_t>(info.st_size);
      memory = ::mmap(nullptr, size_, PROT_READ, MAP_SHARED, fd, 0);
      if (memory == MAP_FAILED) problem = std::strerror(errno);
    }
    ::close(fd);
    if (problem.empty()) {
      memory_ = memory;
      owner_ = info.st_uid;
      device_ = info.st_dev;
      inode_ = info.st_ino;
      problem = view.open(memory_, size_);
    }
    if (problem.empty()) return;
    if (memory_ != nullptr) ::munmap(memory_, size_);
    throw Problem{VITEFA_UNREADABLE, "cannot read '" + path + "': " + problem};
  }
  ~Image() { ::munmap(memory_, size_); }
  Image(const Image&) = delete;
  Image& operator=(const Image&) = delete;

  bool superseded() const { return vitefa::load(view.header().superseded) != 0; }
  bool same_file(const Image& other) const { return device_ == other.device_ && inode_ == other.inode_; }

  ImageView view;

 private:
  void* memory_ = nullptr;
  std::size_t size_ = 0;
  uid_t owner_ = 0;
  dev_t device_ = 0;
  ino_t inode_ = 0;
};
using ImagePtr = std::shared_ptr<const Image>;

std::int64_t milliseconds(clockid_t clock) {
  timespec now{};
  ::clock_gettime(clock, &now);
  return std::int64_t{now.tv_sec} * 1000 + now.tv_nsec / 1000000;
}

// Both times come from the file, so they can be anything.
std::int64_t time_between(std::int64_t begin, std::int64_t end) { return begin < 0 || begin > end ? 0 : end - begin; }

void fill(vitefa_value* value, const ImageView::Item& item) {
  value->text = item.value.data();
  value->length = item.value.size();
  value->type = static_cast<vitefa_type>(item.type);
  value->revision = item.revision;
}

// No C++ exception may leave a C function.
template <class Action>
vitefa_result guarded(Action action) {
  try {
    return action();
  } catch (const Problem& problem) {
    return fail(problem.result, problem.text);
  } catch (const std::bad_alloc&) {
    return fail(VITEFA_NO_MEMORY, "not enough memory");
  } catch (const std::exception& error) {
    return fail(VITEFA_UNREADABLE, error.what());
  }
}

vitefa_result look_up(const Image& image, const char* name, ImageView::Item& item) {
  switch (image.view.find(name, item)) {
    case ImageView::Lookup::found: return VITEFA_OK;
    case ImageView::Lookup::missing: return fail(VITEFA_NOT_FOUND, "setting '" + std::string(name) + "' does not exist");
    case ImageView::Lookup::damaged: break;
  }
  return fail(VITEFA_UNREADABLE, "the shared memory is damaged");
}

}  // namespace

namespace {

// All open handles. A child process gets a copy of them but only the thread that called fork(), so at that moment no
// other thread may be in the middle of using one: its lock would stay closed in the child for ever.
class Handles {
 public:
  static Handles& all() {
    static Handles* const handles = new Handles;  // stays until the end, whatever is destroyed before
    return *handles;
  }
  void add(vitefa_reader* reader) {
    const std::lock_guard<std::mutex> guard(mutex_);
    readers_.insert(reader);
  }
  void remove(vitefa_reader* reader) {
    const std::lock_guard<std::mutex> guard(mutex_);
    readers_.erase(reader);
  }

 private:
  Handles() {
    if (::pthread_atfork([] { all().lock(); }, [] { all().unlock(); }, [] { all().unlock(); }) != 0) throw std::bad_alloc();
  }
  void lock();
  void unlock();

  std::mutex mutex_;
  std::set<vitefa_reader*> readers_;
};

}  // namespace

struct vitefa_reader {
  explicit vitefa_reader(std::string file) : path(std::move(file)), current(std::make_shared<const Image>(path)) { Handles::all().add(this); }
  ~vitefa_reader() { Handles::all().remove(this); }
  vitefa_reader(const vitefa_reader&) = delete;
  vitefa_reader& operator=(const vitefa_reader&) = delete;

  // The newest image that can be read. An agent that died between marking the old image and publishing the new one
  // leaves a mark without a successor; the old image is still the right one then.
  ImagePtr newest() {
    const std::lock_guard<std::mutex> guard(mutex);
    if (!current->superseded()) return current;
    try {
      auto next = std::make_shared<const Image>(path, current.get());
      if (!next->same_file(*current)) current = std::move(next);
    } catch (const Problem&) {
      // Somebody removed or damaged the file. The last good state is better than none.
    }
    return current;
  }

  const std::string path;
  std::mutex mutex;  // only between threads of this process
  ImagePtr current;
};

struct vitefa_snapshot {
  ImagePtr image;
};

namespace {

void Handles::lock() {
  mutex_.lock();
  for (vitefa_reader* const reader : readers_) reader->mutex.lock();
}

void Handles::unlock() {
  for (vitefa_reader* const reader : readers_) reader->mutex.unlock();
  mutex_.unlock();
}

// Shared part of the typed functions: finds the setting and lets `convert` read the text.
template <class T, class Convert>
vitefa_result get_typed(vitefa_reader* reader, const char* name, T fallback, T* target, const char* wanted, Convert convert) {
  if (target == nullptr) return fail(VITEFA_INVALID, "a pointer is null");
  *target = fallback;
  if (reader == nullptr || name == nullptr) return fail(VITEFA_INVALID, "a pointer is null");
  return guarded([&] {
    const ImagePtr image = reader->newest();
    ImageView::Item item;
    const vitefa_result result = look_up(*image, name, item);
    if (result != VITEFA_OK) return result;
    T value{};
    if (!convert(item.value.data(), item.value.data() + item.value.size(), value)) {
      return fail(VITEFA_NO_FIT, "setting '" + std::string(name) + "' is not " + wanted);
    }
    *target = value;
    return VITEFA_OK;
  });
}

template <class T>
bool whole_number(const char* first, const char* last, T& value) {
  const auto result = std::from_chars(first, last, value);
  return result.ec == std::errc() && result.ptr == last;
}

vitefa_result open_reader(const char* directory, const char* name, vitefa_reader** reader) {
  return guarded([&] {
    *reader = new vitefa_reader(std::string(directory) + name);
    return VITEFA_OK;
  });
}

}  // namespace

extern "C" {

const char* vitefa_result_text(vitefa_result result) {
  switch (result) {
    case VITEFA_OK: return "ok";
    case VITEFA_NOT_FOUND: return "the setting does not exist";
    case VITEFA_UNREADABLE: return "the shared memory can not be read";
    case VITEFA_NO_FIT: return "the text does not fit";
    case VITEFA_TIMEOUT: return "nothing has changed";
    case VITEFA_INVALID: return "wrong argument";
    case VITEFA_NO_MEMORY: return "not enough memory";
  }
  return "unknown result";
}

const char* vitefa_last_error(void) { return last_error.c_str(); }

vitefa_result vitefa_open(const char* environment, vitefa_reader** reader) {
  if (reader == nullptr || environment == nullptr) return fail(VITEFA_INVALID, "a pointer is null");
  *reader = nullptr;
  const std::string_view name = environment;
  if (name.empty() || name.size() > 128 || name.find('/') != std::string_view::npos) {
    return fail(VITEFA_INVALID, "this is not the name of an environment");
  }
  return open_reader("/dev/shm/vitefa-", environment, reader);
}

vitefa_result vitefa_open_file(const char* path, vitefa_reader** reader) {
  if (reader == nullptr || path == nullptr) return fail(VITEFA_INVALID, "a pointer is null");
  *reader = nullptr;
  return open_reader("", path, reader);
}

void vitefa_close(vitefa_reader* reader) { delete reader; }

vitefa_result vitefa_get(vitefa_reader* reader, const char* name, char* buffer, size_t size, vitefa_value* value) {
  if (value != nullptr) *value = {buffer, 0, VITEFA_STRING, 0};
  if (buffer != nullptr && size > 0) buffer[0] = '\0';
  if (reader == nullptr || name == nullptr || (buffer == nullptr && size > 0)) return fail(VITEFA_INVALID, "a pointer is null");
  return guarded([&] {
    const ImagePtr image = reader->newest();
    ImageView::Item item;
    const vitefa_result result = look_up(*image, name, item);
    if (result != VITEFA_OK) return result;
    if (value != nullptr) {
      fill(value, item);
      value->text = buffer;
    }
    if (item.value.size() >= size) {
      return fail(VITEFA_NO_FIT, "the buffer needs " + std::to_string(item.value.size() + 1) + " bytes for '" + name + "'");
    }
    std::memcpy(buffer, item.value.data(), item.value.size());
    buffer[item.value.size()] = '\0';
    return VITEFA_OK;
  });
}

vitefa_result vitefa_get_int(vitefa_reader* reader, const char* name, int64_t fallback, int64_t* target) {
  return get_typed(reader, name, fallback, target, "an integer", whole_number<int64_t>);
}

vitefa_result vitefa_get_double(vitefa_reader* reader, const char* name, double fallback, double* target) {
  return get_typed(reader, name, fallback, target, "a number", [](const char* first, const char* last, double& value) {
    // "nan" and "inf" are texts for from_chars, but no numbers for somebody who asks for a limit or a factor.
    const char* digits = first != last && *first == '-' ? first + 1 : first;
    return digits != last && ((*digits >= '0' && *digits <= '9') || *digits == '.') && whole_number(first, last, value);
  });
}

vitefa_result vitefa_get_bool(vitefa_reader* reader, const char* name, int fallback, int* target) {
  return get_typed(reader, name, fallback, target, "'true' or 'false'", [](const char* first, const char* last, int& value) {
    const std::string_view text(first, static_cast<std::size_t>(last - first));
    value = text == "true" ? 1 : 0;
    return text == "true" || text == "false";
  });
}

vitefa_result vitefa_snapshot_take(vitefa_reader* reader, vitefa_snapshot** snapshot) {
  if (snapshot == nullptr) return fail(VITEFA_INVALID, "a pointer is null");
  *snapshot = nullptr;
  if (reader == nullptr) return fail(VITEFA_INVALID, "a pointer is null");
  return guarded([&] {
    *snapshot = new vitefa_snapshot{reader->newest()};
    return VITEFA_OK;
  });
}

void vitefa_snapshot_release(vitefa_snapshot* snapshot) { delete snapshot; }

uint64_t vitefa_snapshot_revision(const vitefa_snapshot* snapshot) {
  return snapshot == nullptr ? 0 : snapshot->image->view.header().revision;
}

size_t vitefa_snapshot_count(const vitefa_snapshot* snapshot) { return snapshot == nullptr ? 0 : snapshot->image->view.count(); }

vitefa_result vitefa_snapshot_get(const vitefa_snapshot* snapshot, const char* name, vitefa_value* value) {
  if (snapshot == nullptr || name == nullptr || value == nullptr) return fail(VITEFA_INVALID, "a pointer is null");
  return guarded([&] {
    ImageView::Item item;
    const vitefa_result result = look_up(*snapshot->image, name, item);
    if (result == VITEFA_OK) fill(value, item);
    return result;
  });
}

vitefa_result vitefa_snapshot_at(const vitefa_snapshot* snapshot, size_t index, const char** name, vitefa_value* value) {
  if (snapshot == nullptr || name == nullptr || value == nullptr) return fail(VITEFA_INVALID, "a pointer is null");
  return guarded([&] {
    if (index >= snapshot->image->view.count()) return fail(VITEFA_NOT_FOUND, "there are not so many settings");
    const auto item = snapshot->image->view.at(index);
    if (!item) return fail(VITEFA_UNREADABLE, "the shared memory is damaged");
    *name = item->name.data();
    fill(value, *item);
    return VITEFA_OK;
  });
}

int vitefa_changed_since(vitefa_reader* reader, uint64_t revision) {
  if (reader == nullptr) return 0;
  try {
    return reader->newest()->view.header().revision != revision ? 1 : 0;
  } catch (const std::bad_alloc&) {
    return 1;  // there is something new, but no memory to look at it
  }
}

vitefa_result vitefa_wait(vitefa_reader* reader, uint64_t revision, int time) {
  if (reader == nullptr) return fail(VITEFA_INVALID, "a pointer is null");
  return guarded([&]() -> vitefa_result {
    const std::int64_t end = time < 0 ? INT64_MAX : milliseconds(CLOCK_MONOTONIC) + time;
    while (true) {
      ImagePtr image = reader->newest();
      // The counter is read before the last look at the image, so a change in between makes the futex return at once.
      const std::uint32_t seen = vitefa::load(image->view.header().wake);
      if (image->superseded()) image = reader->newest();
      if (image->view.header().revision != revision) return VITEFA_OK;
      const std::int64_t left = end - milliseconds(CLOCK_MONOTONIC);
      if (left <= 0) return fail(VITEFA_TIMEOUT, "nothing has changed");
      // An agent that is killed while it publishes wakes nobody, so nobody sleeps for longer than this.
      const std::int64_t nap = std::min<std::int64_t>(left, 500);
      const timespec limit{static_cast<time_t>(nap / 1000), static_cast<long>(nap % 1000 * 1000000)};
      ::syscall(SYS_futex, &image->view.header().wake, FUTEX_WAIT, seen, &limit, nullptr, 0);
    }
  });
}

vitefa_result vitefa_get_state(vitefa_reader* reader, vitefa_state* state) {
  if (reader == nullptr || state == nullptr) return fail(VITEFA_INVALID, "a pointer is null");
  std::memset(state, 0, sizeof *state);
  return guarded([&] {
    const ImagePtr image = reader->newest();
    const vitefa::ImageHeader& header = image->view.header();
    const std::string_view name = image->view.environment();
    std::memcpy(state->environment, name.data(), name.size());
    state->exists = header.identity_sequence != 0 ? 1 : 0;
    state->identity = header.identity_sequence ^ header.identity_random;
    state->revision = header.revision;
    state->settings = header.count;
    state->connected = vitefa::load(header.connected) != 0 ? 1 : 0;
    state->last_contact = vitefa::load(header.contact);
    const std::int64_t boottime = vitefa::load(header.contact_boottime);
    state->contact_age = state->last_contact == 0 ? -1
                         : boottime != 0          ? time_between(boottime, milliseconds(CLOCK_BOOTTIME))
                                                  : time_between(state->last_contact, milliseconds(CLOCK_REALTIME));
    return VITEFA_OK;
  });
}

}  // extern "C"
