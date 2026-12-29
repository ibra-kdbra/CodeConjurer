#pragma once

#include <sys/types.h>

#include <cstdint>
#include <set>
#include <string>

#include "system/log.h"
#include "system/loop.h"

namespace vitefa {

// Runs the program of `on_change`. Only one runs at a time; what changes meanwhile is told to the next one.
class Hook {
 public:
  Hook(Loop& loop, Log& log, std::string environment) : loop_(loop), log_(log), environment_(std::move(environment)) {}
  ~Hook();
  Hook(const Hook&) = delete;
  Hook& operator=(const Hook&) = delete;

  void configure(const std::string& program, std::int64_t timeout);
  void changed(const std::set<std::string>& names, std::uint64_t revision);
  void child_ended();  // to be called after SIGCHLD

 private:
  void start();
  void end_program(int signal);

  Loop& loop_;
  Log& log_;
  std::string environment_;
  std::string program_;
  std::int64_t timeout_ = 0;
  std::set<std::string> names_;
  std::uint64_t revision_ = 0;
  bool waiting_ = false;
  pid_t child_ = -1;
  std::int64_t started_ = 0;
  Loop::Timer timer_;
};

}  // namespace vitefa
