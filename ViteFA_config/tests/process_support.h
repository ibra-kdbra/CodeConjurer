#pragma once

#include <arpa/inet.h>
#include <fcntl.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <poll.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "temporary_directory.h"

namespace vitefa::test {

using Words = std::vector<std::string>;

inline bool eventually(const std::function<bool()>& condition, int limit_ms = 20000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(limit_ms);
  while (!condition()) {
    if (std::chrono::steady_clock::now() > end) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return true;
}

// A started program whose output goes to files. It is killed at the latest when the object is destroyed.
class Process {
 public:
  Process(const Words& words, const std::string& directory, const Words& variables = {}, int input = -1, int output = -1) : directory_(directory) {
    static int counter = 0;
    const std::string base = directory + "/run" + std::to_string(++counter);
    out_path_ = base + ".out";
    err_path_ = base + ".err";
    std::vector<char*> arguments;
    for (const std::string& word : words) arguments.push_back(const_cast<char*>(word.c_str()));
    arguments.push_back(nullptr);
    // A clean set of variables: what the user of this machine has configured must not matter.
    Words all = {"PATH=/usr/bin:/bin", "HOME=" + directory, "TZ=UTC"};
    for (const std::string& variable : variables) {
      const std::string name = variable.substr(0, variable.find('=') + 1);
      all.erase(std::remove_if(all.begin(), all.end(), [&](const std::string& old) { return old.rfind(name, 0) == 0; }), all.end());
      all.push_back(variable);
    }
    std::vector<char*> environment;
    for (const std::string& variable : all) environment.push_back(const_cast<char*>(variable.c_str()));
    environment.push_back(nullptr);
    pid_ = ::fork();
    if (pid_ < 0) throw std::runtime_error("fork failed");
    if (pid_ == 0) {
      const int in = input >= 0 ? input : ::open("/dev/null", O_RDONLY);
      const int out = output >= 0 ? output : ::open(out_path_.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
      const int err = ::open(err_path_.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
      ::dup2(in, 0);
      ::dup2(out, 1);
      ::dup2(err, 2);
      for (int fd = 3; fd < 200; ++fd) ::close(fd);
      if (::chdir(directory.c_str()) != 0) ::_exit(126);
      ::execvpe(arguments[0], arguments.data(), environment.data());
      ::_exit(127);
    }
  }
  ~Process() {
    if (pid_ > 0) {
      ::kill(pid_, SIGKILL);
      wait();
    }
  }
  Process(const Process&) = delete;
  Process& operator=(const Process&) = delete;

  void send(int signal) const { ::kill(pid_, signal); }
  // Exit status, or 1000 + signal.
  int wait() {
    if (pid_ <= 0) return status_;
    int status = 0;
    while (::waitpid(pid_, &status, 0) < 0 && errno == EINTR) {
    }
    pid_ = -1;
    status_ = WIFSIGNALED(status) ? 1000 + WTERMSIG(status) : WEXITSTATUS(status);
    return status_;
  }
  bool running() {
    if (pid_ <= 0) return false;
    int status = 0;
    if (::waitpid(pid_, &status, WNOHANG) == 0) return true;
    pid_ = -1;
    status_ = WIFSIGNALED(status) ? 1000 + WTERMSIG(status) : WEXITSTATUS(status);
    return false;
  }
  int stop(int signal = SIGTERM) {
    if (pid_ > 0) send(signal);
    return wait();
  }
  pid_t pid() const { return pid_; }
  std::string out() const { return read_text(out_path_); }
  std::string err() const { return read_text(err_path_); }

 private:
  std::string directory_;
  std::string out_path_;
  std::string err_path_;
  pid_t pid_ = -1;
  int status_ = -1;
};

struct Result {
  int status = 0;
  std::string out;
  std::string err;
};

inline std::ostream& operator<<(std::ostream& stream, const Result& result) {
  return stream << "status " << result.status << "\nout: " << result.out << "\nerr: " << result.err;
}

// One installation in a directory of its own: store, server, keys, agents.
class Site {
 public:
  Site() { variables_ = {"VITEFA_KEY_FILE=" + (directory / "store/admin.key")}; }

  Result run(const Words& arguments, const Words& variables = {}, const std::string& input = "") {
    Words words = {VITEFA_PROGRAM};
    words.insert(words.end(), arguments.begin(), arguments.end());
    Words all = variables_;
    all.insert(all.end(), variables.begin(), variables.end());
    int in = -1;
    if (!input.empty()) {
      write_text(directory / "input", input);
      in = ::open((directory / "input").c_str(), O_RDONLY | O_CLOEXEC);
    }
    Process process(words, directory.path(), all, in);
    if (in >= 0) ::close(in);
    Result result;
    result.status = process.wait();
    result.out = process.out();
    result.err = process.err();
    return result;
  }
  // Must succeed and print nothing on standard error.
  std::string ok(const Words& arguments, const Words& variables = {}, const std::string& input = "") {
    const Result result = run(arguments, variables, input);
    EXPECT_EQ(result.status, 0) << text(arguments) << "\n" << result;
    EXPECT_EQ(result.err, "") << text(arguments);
    return result.out;
  }
  // Must fail with this status, print nothing on standard output, and one line with this text on standard error.
  void fails(int status, const std::string& message, const Words& arguments, const Words& variables = {}) {
    const Result result = run(arguments, variables);
    EXPECT_EQ(result.status, status) << text(arguments) << "\n" << result;
    EXPECT_EQ(result.out, "") << text(arguments);
    EXPECT_NE(result.err.find(message), std::string::npos) << text(arguments) << "\n" << result;
    EXPECT_EQ(result.err.rfind("vitefa: ", 0), 0U) << result;
    EXPECT_EQ(std::count(result.err.begin(), result.err.end(), '\n'), 1) << result;
  }
  static std::string text(const Words& arguments) {
    std::string result = "vitefa";
    for (const std::string& word : arguments) result += " " + word.substr(0, 60);
    return result;
  }

  std::unique_ptr<Process> start(const Words& arguments) {
    Words words = {VITEFA_PROGRAM};
    words.insert(words.end(), arguments.begin(), arguments.end());
    auto process = std::make_unique<Process>(words, directory.path(), variables_);
    EXPECT_TRUE(eventually([&] { return process->out().find('\n') != std::string::npos || !process->running(); }));
    return process;
  }
  static std::string address_in(const std::string& line) {
    const std::string before = "listening on ";
    const std::size_t at = line.find(before);
    if (at == std::string::npos) return "";
    return line.substr(at + before.size(), line.find('\n') - at - before.size());
  }

  void init() { ok({"init", "store", "--name", "main"}); }
  void start_server(const std::string& more = "") {
    if (address.empty()) address = "127.0.0.1:0";
    write_text(directory / "server.conf", "[server]\nstore = store\nlisten = " + address + "\n" + more);
    server = start({"server", "--config", "server.conf"});
    address = address_in(server->out());
    ASSERT_FALSE(address.empty()) << server->err();
    if (variables_.size() == 1) variables_.push_back("VITEFA_SERVER=" + address);
    variables_[1] = "VITEFA_SERVER=" + address;
  }
  std::string agent_text(const std::string& name, const std::string& environment, const std::string& more = "") {
    if (!std::filesystem::exists(directory / "agent.key")) ok({"key", "add", "agent", "--role", "agent"});
    return "[agent]\nenvironment = " + environment + "\nkey_file = agent.key\nname = " + name + "\nshm_file = " + name + ".shm\ncache_file = " +
           name + ".cache\n" + (more.find("server =") == std::string::npos ? "server = " + address + "\n" : "") + more;
  }
  std::unique_ptr<Process> start_agent(const std::string& name, const std::string& environment, const std::string& more = "") {
    write_text(directory / (name + ".conf"), agent_text(name, environment, more));
    return start({"agent", "--config", name + ".conf"});
  }

  TemporaryDirectory directory;
  std::string address;
  std::unique_ptr<Process> server;

 private:
  Words variables_;
};

}  // namespace vitefa::test
