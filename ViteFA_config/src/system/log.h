#pragma once

#include <string>

#include "core/config.h"
#include "system/clock.h"
#include "system/file.h"

namespace vitefa {

// One line for each message: time, level, text. Callers never pass secrets or values of settings.
class Log {
 public:
  Log(LogLevel level, Clock& clock) : level_(level), clock_(clock) {}

  // Two steps, so that a file that can not be opened is noticed before anything else is changed.
  static Fd open_file(const std::string& path);  // empty: standard error. Throws Error.
  void use(Fd file, LogLevel level);

  void error(const std::string& text) { write(LogLevel::error, text); }
  void warning(const std::string& text) { write(LogLevel::warning, text); }
  void info(const std::string& text) { write(LogLevel::info, text); }
  void debug(const std::string& text) { write(LogLevel::debug, text); }

 private:
  void write(LogLevel level, const std::string& text);

  LogLevel level_;
  Clock& clock_;
  Fd file_;
};

}  // namespace vitefa
