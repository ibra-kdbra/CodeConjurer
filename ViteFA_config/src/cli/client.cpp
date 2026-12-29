#include "cli/client.h"

#include <unistd.h>

#include <cerrno>
#include <cstdlib>

#include "core/text.h"
#include "system/file.h"

namespace vitefa {
namespace {

constexpr std::size_t kLargestAnswer = std::size_t{3} << 30;

std::optional<std::string> variable(const char* name) {
  const char* value = std::getenv(name);
  if (value == nullptr || value[0] == '\0') return std::nullopt;
  return value;
}

bool is_there(const std::string& path) { return ::access(path.c_str(), F_OK) == 0; }

std::optional<std::string> client_file(const Arguments& arguments) {
  if (const auto given = arguments.get("config")) return given;
  std::string base = variable("XDG_CONFIG_HOME").value_or("");
  if (base.empty()) {
    if (const auto home = variable("HOME")) base = *home + "/.config";
  }
  if (!base.empty() && is_there(base + "/vitefa/client.conf")) return base + "/vitefa/client.conf";
  if (is_there("/etc/vitefa/client.conf")) return "/etc/vitefa/client.conf";
  return std::nullopt;
}

}  // namespace

Output& Output::operator<<(std::string_view text) {
  buffer_ += text;
  if (buffer_.size() >= std::size_t{1} << 16) flush();
  return *this;
}

void Output::flush() {
  const std::string bytes = std::move(buffer_);
  buffer_.clear();
  try {
    write_all(STDOUT_FILENO, bytes, "standard output");
  } catch (const StorageError& problem) {
    throw Error(Status::refused, problem.what());
  }
}

bool Output::is_terminal() { return ::isatty(STDOUT_FILENO) == 1; }

Config load_config(const std::string& path) {
  const std::string text = read_file(path, std::uint64_t{1} << 20, Status::usage);
  std::vector<std::string> problems;
  Config config = parse_config(text, path, problems);
  if (!config.server && !config.agent && !config.client && problems.empty()) {
    problems.push_back(path + ": there is no section [server], [agent] or [client]");
  }
  if (problems.empty()) return config;
  std::string all;
  for (const std::string& problem : problems) all += (all.empty() ? "" : "\n") + problem;
  throw Error(Status::usage, all);
}

Client::Client(const Arguments& arguments) {
  for (const std::string& text : arguments.all("server")) servers_.push_back(parse_endpoint(text));
  if (servers_.empty()) {
    std::string list = variable("VITEFA_SERVER").value_or("");
    while (!list.empty()) {
      const std::size_t comma = list.find(',');
      servers_.push_back(parse_endpoint(trim(std::string_view(list).substr(0, comma))));
      list.erase(0, comma == std::string::npos ? list.size() : comma + 1);
    }
  }
  std::string key_path = arguments.get("key").value_or(variable("VITEFA_KEY_FILE").value_or(""));
  const auto file = client_file(arguments);
  if (file && (servers_.empty() || key_path.empty() || arguments.has("config"))) {
    const Config config = load_config(*file);
    if (!config.client) throw Error(Status::usage, *file + ": there is no section [client]");
    if (servers_.empty()) servers_ = config.client->servers;
    if (key_path.empty()) key_path = config.client->key_file;
  }
  if (servers_.empty()) servers_.push_back({"127.0.0.1", kDefaultPort});
  if (key_path.empty()) throw Error(Status::usage, "no key is given; use --key FILE, the variable VITEFA_KEY_FILE or a client.conf");
  key_ = read_key_file(key_path);
}

Client::~Client() {
  if (channel_) channel_->finish(Status::ok, "finished");
}

void Client::connect() {
  channel_.reset();
  while (next_server_ < servers_.size()) {
    std::optional<Error> failure;
    Dialer dialer(
        loop_, servers_[next_server_], key_, Purpose::administration,
        [&](std::shared_ptr<Channel> channel, const Welcome&) {
          channel_ = std::move(channel);
          channel_->set_max_message(kLargestAnswer);
          // Already here: what came together with the greeting, the end of the connection too, is read next.
          Channel::Events events;
          events.message = [this](MessageKind kind, std::string content) { answers_.push_back({kind, std::move(content)}); };
          events.closed = [this](Status status, const std::string& reason) { lost_ = Error(status, reason); };
          channel_->set_events(std::move(events));
        },
        [&](Status status, const std::string& reason) { failure = Error(status, reason); });
    ++next_server_;
    while (!channel_ && !failure) loop_.run_once(-1);
    if (channel_) return;
    if (failure->status() != Status::unreachable) throw *failure;
    problems_ += (problems_.empty() ? "" : "; ") + std::string(failure->what());
  }
  throw Error(Status::unreachable, problems_);
}

std::string Client::exchange(MessageKind kind, const std::string& content, MessageKind expected, bool changes_something) {
  if (!channel_) connect();
  while (true) {
    channel_->send_bytes(kind, content);
    while (answers_.empty() && !lost_) loop_.run_once(-1);
    if (answers_.empty()) {
      if (lost_->status() != Status::unreachable && lost_->status() != Status::ok) throw *lost_;
      throw Error(Status::unreachable, "the connection was lost before the answer came: " + std::string(lost_->what()) +
                                           (changes_something ? "; it is unknown whether the change was made, see 'vitefa history' or the lists" : ""));
    }
    const Answer answer = std::move(answers_.front());
    answers_.erase(answers_.begin());
    if (answer.kind == expected) return answer.content;
    Refusal refusal;
    if (answer.kind != MessageKind::failure || !decode(answer.content, refusal)) {
      throw Error(Status::refused, "the server sent an answer that can not be understood");
    }
    if (!refusal.only_primary || next_server_ >= servers_.size()) throw Error(refusal.status, printable(refusal.text));
    connect();  // another server of the list may be the primary
  }
}

std::optional<std::string> Client::next(MessageKind expected) {
  while (answers_.empty() && !lost_ && !interrupted_) loop_.run_once(-1);
  if (interrupted_) return std::nullopt;
  if (answers_.empty()) {
    const bool gone = lost_->status() == Status::unreachable || lost_->status() == Status::ok;
    throw Error(gone ? Status::unreachable : lost_->status(), lost_->what());
  }
  const Answer answer = std::move(answers_.front());
  answers_.erase(answers_.begin());
  if (answer.kind != expected) throw Error(Status::refused, "the server sent a message that can not be understood");
  return answer.content;
}

}  // namespace vitefa
