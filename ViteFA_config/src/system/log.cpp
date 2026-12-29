#include "system/log.h"

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <ctime>

#include "core/text.h"

namespace vitefa {
namespace {

std::int64_t milliseconds(clockid_t id) {
  timespec now{};
  ::clock_gettime(id, &now);
  return std::int64_t{now.tv_sec} * 1000 + now.tv_nsec / 1000000;
}

class SystemClock : public Clock {
 public:
  std::int64_t monotonic() override { return milliseconds(CLOCK_MONOTONIC); }
  std::int64_t wall() override { return milliseconds(CLOCK_REALTIME); }
};

}  // namespace

Clock& Clock::system() {
  static SystemClock clock;
  return clock;
}

Fd Log::open_file(const std::string& path) {
  if (path.empty()) return Fd();
  Fd file(::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0640));
  if (!file) throw Error(Status::refused, "cannot open log file '" + path + "': " + error_text(errno));
  return file;
}

void Log::use(Fd file, LogLevel level) {
  file_ = std::move(file);
  level_ = level;
}

void Log::write(LogLevel level, const std::string& text) {
  if (level > level_) return;
  static const char* const names[] = {"error", "warning", "info", "debug"};
  const std::string line = format_time(clock_.wall()) + " " + names[static_cast<int>(level)] + ": " + printable(text) + "\n";
  // A log that can not be written must not stop the work.
  [[maybe_unused]] const ssize_t written = ::write(file_ ? file_.get() : STDERR_FILENO, line.data(), line.size());
}

}  // namespace vitefa
