#include "system/loop.h"

#include <sys/signalfd.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>

namespace vitefa {
namespace {

[[noreturn]] void loop_error(const char* action) {
  throw Error(Status::refused, std::string("cannot ") + action + ": " + error_text(errno));
}

}  // namespace

Loop::Loop(Clock& clock) : clock_(clock), epoll_(::epoll_create1(EPOLL_CLOEXEC)) {
  if (!epoll_) loop_error("create an event queue");
}

void Loop::watch(int fd, std::uint32_t events, FileAction action) {
  const std::uint64_t number = next_number_++;
  epoll_event event{};
  event.events = events;
  event.data.u64 = number;
  if (::epoll_ctl(epoll_.get(), EPOLL_CTL_ADD, fd, &event) != 0) loop_error("watch a file");
  numbers_[fd] = number;
  watches_[number] = std::make_shared<Watch>(Watch{fd, std::move(action)});
}

void Loop::change(int fd, std::uint32_t events) {
  epoll_event event{};
  event.events = events;
  event.data.u64 = numbers_.at(fd);
  if (::epoll_ctl(epoll_.get(), EPOLL_CTL_MOD, fd, &event) != 0) loop_error("watch a file");
}

void Loop::forget(int fd) {
  const auto found = numbers_.find(fd);
  if (found == numbers_.end()) return;
  ::epoll_ctl(epoll_.get(), EPOLL_CTL_DEL, fd, nullptr);
  watches_.erase(found->second);
  numbers_.erase(found);
}

Loop::Timer Loop::after(std::int64_t milliseconds, Action action) {
  const Timer timer{now() + std::max<std::int64_t>(0, milliseconds), next_number_++};
  timers_.emplace(timer, std::move(action));
  return timer;
}

void Loop::cancel(Timer& timer) {
  if (timer.number != 0) timers_.erase(timer);
  timer = Timer{};
}

void Loop::soon(Action action) { soon_.push_back(std::move(action)); }

void Loop::run() {
  stopped_ = false;
  while (!stopped_) run_once(-1);
}

void Loop::run_once(std::int64_t milliseconds) {
  std::int64_t wait = milliseconds < 0 ? INT_MAX : milliseconds;
  if (!timers_.empty()) wait = std::min(wait, std::max<std::int64_t>(0, timers_.begin()->first.due - now()));
  if (!soon_.empty()) wait = 0;
  std::array<epoll_event, 256> events;
  const int count = ::epoll_wait(epoll_.get(), events.data(), static_cast<int>(events.size()),
                                 static_cast<int>(std::min<std::int64_t>(wait, INT_MAX)));
  if (count < 0 && errno != EINTR) loop_error("wait for events");
  for (int i = 0; i < count; ++i) {
    // The structure is packed on some machines, so its members must be copied: a reference to one can be misaligned.
    const epoll_event& event = events[static_cast<std::size_t>(i)];
    const std::uint64_t number = event.data.u64;
    const std::uint32_t happened = event.events;
    const auto found = watches_.find(number);
    if (found == watches_.end()) continue;  // forgotten by an earlier callback of this round
    const std::shared_ptr<Watch> watch = found->second;
    watch->action(happened);
  }
  // Timers that are set by the callbacks below wait for the next round, so files get their turn.
  const Timer limit{now(), next_number_};
  while (!timers_.empty() && timers_.begin()->first < limit) {
    auto node = timers_.extract(timers_.begin());
    node.mapped()();
  }
  for (std::size_t left = soon_.size(); left > 0 && !soon_.empty(); --left) {
    const Action action = std::move(soon_.front());
    soon_.pop_front();
    action();
  }
}

SignalWatch::SignalWatch(Loop& loop, std::initializer_list<int> signals, std::function<void(int)> action) : loop_(loop) {
  sigset_t set;
  sigemptyset(&set);
  for (const int signal : signals) sigaddset(&set, signal);
  if (::pthread_sigmask(SIG_BLOCK, &set, &old_) != 0) loop_error("block signals");
  fd_ = Fd(::signalfd(-1, &set, SFD_CLOEXEC | SFD_NONBLOCK));
  if (!fd_) loop_error("watch signals");
  loop_.watch(fd_.get(), EPOLLIN, [this, action = std::move(action)](std::uint32_t) {
    signalfd_siginfo info{};
    while (::read(fd_.get(), &info, sizeof info) == sizeof info) action(static_cast<int>(info.ssi_signo));
  });
}

SignalWatch::~SignalWatch() {
  loop_.forget(fd_.get());
  ::pthread_sigmask(SIG_SETMASK, &old_, nullptr);
}

}  // namespace vitefa
