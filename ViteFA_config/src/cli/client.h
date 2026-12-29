#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "cli/arguments.h"
#include "core/config.h"
#include "net/dialer.h"

namespace vitefa {

// Collects results and writes them to standard output. Throws Error(refused) if that fails.
class Output {
 public:
  Output() = default;
  ~Output() = default;
  Output(const Output&) = delete;
  Output& operator=(const Output&) = delete;
  Output& operator<<(std::string_view text);
  void flush();
  static bool is_terminal();

 private:
  std::string buffer_;
};

Config load_config(const std::string& path);  // throws Error(usage) with all problems, one in a line

// Talks to the first server that answers and waits for each reply.
class Client {
 public:
  explicit Client(const Arguments& arguments);
  ~Client();

  // Is done by the first request, too. Called before only if something else has to wait for it.
  void connect();

  // Sends a request and returns the answer. Throws Error for a refusal, a lost connection or another kind of answer.
  template <class Reply, class Request>
  Reply ask(MessageKind kind, const Request& request, MessageKind expected, bool changes_something = false) {
    Reply reply;
    const std::string content = exchange(kind, encode(request), expected, changes_something);
    if (!decode(content, reply)) throw Error(Status::refused, "the server sent an answer that can not be understood");
    return reply;
  }
  // The next message that the server sends by itself, or nothing after an interrupt by the user.
  std::optional<std::string> next(MessageKind expected);
  void interrupt() { interrupted_ = true; }
  Loop& loop() { return loop_; }

 private:
  struct Answer {
    MessageKind kind = MessageKind::alive;
    std::string content;
  };
  std::string exchange(MessageKind kind, const std::string& content, MessageKind expected, bool changes_something);

  Loop loop_;
  std::vector<Endpoint> servers_;
  KeyFile key_;
  std::size_t next_server_ = 0;
  std::shared_ptr<Channel> channel_;
  std::vector<Answer> answers_;
  std::optional<Error> lost_;
  std::string problems_;
  bool interrupted_ = false;
};

}  // namespace vitefa
