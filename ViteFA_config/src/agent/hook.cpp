#include "agent/hook.h"

#include <fcntl.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <vector>

#include "core/text.h"

namespace vitefa {
namespace {

constexpr std::int64_t kGrace = 2000;  // between SIGTERM and SIGKILL

}  // namespace

Hook::~Hook() {
  loop_.cancel(timer_);
  if (child_ > 0) end_program(SIGTERM);
}

void Hook::configure(const std::string& program, std::int64_t timeout) {
  program_ = program;
  timeout_ = timeout;
}

void Hook::end_program(int signal) { ::kill(-child_, signal); }  // the whole process group

void Hook::changed(const std::set<std::string>& names, std::uint64_t revision) {
  if (program_.empty()) return;
  names_.insert(names.begin(), names.end());
  revision_ = revision;
  waiting_ = true;
  if (child_ < 0) start();
}

void Hook::start() {
  waiting_ = false;
  std::string input;
  for (const std::string& name : names_) input += name + "\n";
  // A file and not a pipe: the program may read it whenever it wants, or not at all.
  const Fd file(::memfd_create("vitefa-names", MFD_CLOEXEC));
  try {
    if (!file) throw StorageError(error_text(errno));
    write_all(file.get(), input, "the list of names");
  } catch (const StorageError& problem) {
    log_.error("on_change: " + std::string(problem.what()));
    return;
  }
  ::lseek(file.get(), 0, SEEK_SET);

  const std::string environment = "VITEFA_ENVIRONMENT=" + environment_;
  const std::string revision = "VITEFA_REVISION=" + std::to_string(revision_);
  std::vector<char*> variables;
  for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
    const std::string_view text = *entry;
    if (!starts_with(text, "VITEFA_") && !starts_with(text, "NOTIFY_SOCKET=")) variables.push_back(*entry);
  }
  variables.push_back(const_cast<char*>(environment.c_str()));
  variables.push_back(const_cast<char*>(revision.c_str()));
  variables.push_back(nullptr);
  char* const arguments[] = {const_cast<char*>(program_.c_str()), nullptr};

  posix_spawn_file_actions_t actions;
  posix_spawnattr_t attributes;
  ::posix_spawn_file_actions_init(&actions);
  ::posix_spawnattr_init(&attributes);
  ::posix_spawn_file_actions_adddup2(&actions, file.get(), STDIN_FILENO);
  sigset_t none;
  sigset_t all;
  sigemptyset(&none);
  sigfillset(&all);
  ::posix_spawnattr_setsigmask(&attributes, &none);
  ::posix_spawnattr_setsigdefault(&attributes, &all);
  ::posix_spawnattr_setpgroup(&attributes, 0);
  ::posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETPGROUP);
  const int error = ::posix_spawn(&child_, program_.c_str(), &actions, &attributes, arguments, variables.data());
  ::posix_spawnattr_destroy(&attributes);
  ::posix_spawn_file_actions_destroy(&actions);
  if (error != 0) {
    child_ = -1;
    log_.error("on_change: cannot start '" + program_ + "': " + error_text(error));
    return;
  }
  names_.clear();  // not earlier: if there was no start, the next one tells about these, too
  started_ = loop_.now();
  timer_ = loop_.after(timeout_, [this] {
    log_.warning("on_change: '" + program_ + "' has not ended after " + format_duration(timeout_) + " and is stopped");
    end_program(SIGTERM);
    timer_ = loop_.after(kGrace, [this] {
      timer_ = {};
      end_program(SIGKILL);
    });
  });
}

void Hook::child_ended() {
  if (child_ < 0) return;
  int status = 0;
  const pid_t ended = ::waitpid(child_, &status, WNOHANG);
  if (ended != child_) return;
  loop_.cancel(timer_);
  child_ = -1;
  const std::string text = "on_change: '" + program_ + "' ended after " + format_duration(loop_.now() - started_) +
                           (WIFSIGNALED(status) ? " with signal " + std::to_string(WTERMSIG(status))
                                                : " with status " + std::to_string(WEXITSTATUS(status)));
  if (status == 0) {
    log_.info(text);
  } else {
    log_.warning(text);
  }
  if (waiting_) start();
}

}  // namespace vitefa
