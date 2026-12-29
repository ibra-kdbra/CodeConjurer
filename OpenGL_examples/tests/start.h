// Starts the example programs and collects what they say.
#pragma once
#include <gtest/gtest.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "kit/image.h"

struct Finished {
  int status = -1;  // of exit(), or 128 + number of the signal
  std::string out, err;
};

struct Where {
  std::string folder;                                       // working directory; empty: as it is
  std::vector<std::pair<std::string, std::string>> with{};  // added to the environment
  std::vector<std::string> without{};                       // removed from it
};

// A program that runs beside the test. It is stopped at the latest when the object ends.
class Running {
 public:
  Running(const std::string& program, std::vector<std::string> arguments, const Where& where = {}) {
    int out[2], err[2];
    if (pipe(out) != 0 || pipe(err) != 0) std::abort();
    std::vector<char*> argv{const_cast<char*>(program.c_str())};
    for (std::string& argument : arguments) argv.push_back(argument.data());
    argv.push_back(nullptr);
    pid_ = fork();
    if (pid_ == 0) {
      dup2(out[1], 1);
      dup2(err[1], 2);
      for (const int end : {out[0], out[1], err[0], err[1]}) close(end);
      // Mesa keeps compiled shaders and tells its warnings only once; here they are wanted every time.
      setenv("MESA_SHADER_CACHE_DISABLE", "true", 1);
      for (const auto& [name, value] : where.with) setenv(name.c_str(), value.c_str(), 1);
      for (const std::string& name : where.without) unsetenv(name.c_str());
      if (!where.folder.empty() && chdir(where.folder.c_str()) != 0) _exit(126);
      execv(program.c_str(), argv.data());
      _exit(127);
    }
    close(out[1]);
    close(err[1]);
    pipes_[0] = out[0];
    pipes_[1] = err[0];
  }
  ~Running() {
    if (!done_) {
      kill(pid_, SIGKILL);
      waitpid(pid_, nullptr, 0);
    }
    for (const int end : pipes_)
      if (end >= 0) close(end);
  }
  Running(const Running&) = delete;
  Running& operator=(const Running&) = delete;

  pid_t pid() const { return pid_; }

  bool running() {
    int status = 0;
    if (!done_ && waitpid(pid_, &status, WNOHANG) == pid_) finish(status);
    return !done_;
  }

  // Waits for the end. A program that takes longer than `seconds` is stopped and has the status 124.
  Finished wait(double seconds = 120) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    std::string* texts[2] = {&result_.out, &result_.err};
    while (pipes_[0] >= 0 || pipes_[1] >= 0) {
      pollfd wanted[2] = {{pipes_[0], POLLIN, 0}, {pipes_[1], POLLIN, 0}};
      poll(wanted, 2, 50);
      for (int i = 0; i < 2; ++i) {
        if (pipes_[i] < 0 || !wanted[i].revents) continue;
        char buffer[65536];
        const ssize_t count = read(pipes_[i], buffer, sizeof buffer);
        if (count > 0) texts[i]->append(buffer, size_t(count));
        else close(std::exchange(pipes_[i], -1));
      }
      if (std::chrono::steady_clock::now() > end) {
        kill(pid_, SIGKILL);
        waitpid(pid_, nullptr, 0);
        done_ = true;
        result_.status = 124;
        return result_;
      }
    }
    if (!done_) {
      int status = 0;
      waitpid(pid_, &status, 0);
      finish(status);
    }
    return result_;
  }

 private:
  void finish(int status) {
    done_ = true;
    result_.status = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
  }
  pid_t pid_ = -1;
  int pipes_[2] = {-1, -1};
  bool done_ = false;
  Finished result_;
};

inline Finished start(const std::string& program, std::vector<std::string> arguments, const Where& where = {}) {
  return Running(program, std::move(arguments), where).wait();
}

// The list that CMake writes: one line for each example with its name and its program.
inline std::vector<std::pair<std::string, std::string>> programs() {
  std::vector<std::pair<std::string, std::string>> all;
  std::ifstream in(PROGRAM_LIST);
  for (std::string line; std::getline(in, line);)
    if (const size_t gap = line.find(' '); gap != std::string::npos) all.push_back({line.substr(0, gap), line.substr(gap + 1)});
  return all;
}

inline std::string programOf(const std::string& name) {
  for (const auto& [each, path] : programs())
    if (each == name) return path;
  return "";
}

inline std::vector<std::string> names() {
  std::vector<std::string> all;
  for (const auto& entry : programs()) all.push_back(entry.first);
  return all;
}

// Folder for the files of one test program, deleted at the end.
inline const std::filesystem::path& scratch() {
  struct Folder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / ("gl_examples_" + std::to_string(getpid()));
    Folder() { std::filesystem::create_directories(path); }
    ~Folder() {
      std::error_code ignored;
      std::filesystem::remove_all(path, ignored);
    }
  };
  static const Folder folder;
  return folder.path;
}

struct KeyLine {
  std::string key, label;
  bool atStart = false;
};

// The keys that belong to the example itself, from the output of --keys.
inline std::vector<KeyLine> ownKeys(const std::string& name) {
  std::vector<KeyLine> keys;
  std::istringstream in(start(programOf(name), {"--keys"}).out);
  for (std::string line; std::getline(in, line) && line != "Camera";) {
    if (line.rfind("  ", 0) != 0) continue;
    KeyLine key;
    key.key = line.substr(2, line.find(' ', 2) - 2);
    key.label = line.substr(line.find_first_not_of(' ', 2 + key.key.size()));
    const std::string mark = " (at the start)";
    if (key.label.size() > mark.size() && key.label.rfind(mark) == key.label.size() - mark.size()) {
      key.atStart = true;
      key.label.resize(key.label.size() - mark.size());
    }
    keys.push_back(key);
  }
  return keys;
}
