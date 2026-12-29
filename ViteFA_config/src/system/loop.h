#pragma once

#include <sys/epoll.h>

#include <csignal>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <unordered_map>

#include "system/clock.h"
#include "system/file.h"

namespace vitefa {

// Waits for files and times in one thread. Everything that a server or an agent does happens in its callbacks, so no
// locks are needed.
class Loop {
 public:
  using Action = std::function<void()>;
  using FileAction = std::function<void(std::uint32_t events)>;

  struct Timer {
    std::int64_t due = 0;
    std::uint64_t number = 0;  // 0: none
    bool operator<(const Timer& other) const { return due != other.due ? due < other.due : number < other.number; }
  };

  explicit Loop(Clock& clock = Clock::system());

  Clock& clock() { return clock_; }
  std::int64_t now() { return clock_.monotonic(); }

  void watch(int fd, std::uint32_t events, FileAction action);
  void change(int fd, std::uint32_t events);
  void forget(int fd);

  Timer after(std::int64_t milliseconds, Action action);
  void cancel(Timer& timer);
  void soon(Action action);  // after the current callback has returned

  void run();
  void stop() { stopped_ = true; }
  // One round. Waits at most so long, -1: until something happens.
  void run_once(std::int64_t milliseconds);

 private:
  struct Watch {
    int fd = -1;
    FileAction action;
  };

  Clock& clock_;
  Fd epoll_;
  std::uint64_t next_number_ = 1;
  std::unordered_map<int, std::uint64_t> numbers_;
  // Events carry the number and not the file descriptor, which may already belong to another connection.
  std::unordered_map<std::uint64_t, std::shared_ptr<Watch>> watches_;
  std::map<Timer, Action> timers_;
  std::deque<Action> soon_;
  bool stopped_ = false;
};

// Makes the given signals events of the loop for as long as the object exists.
class SignalWatch {
 public:
  SignalWatch(Loop& loop, std::initializer_list<int> signals, std::function<void(int)> action);
  ~SignalWatch();
  SignalWatch(const SignalWatch&) = delete;
  SignalWatch& operator=(const SignalWatch&) = delete;

 private:
  Loop& loop_;
  Fd fd_;
  sigset_t old_;
};

}  // namespace vitefa
