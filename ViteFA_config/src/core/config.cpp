#include "core/config.h"

#include <functional>
#include <map>
#include <utility>

#include "core/error.h"
#include "core/text.h"

namespace vitefa {
namespace {

struct Entry {
  std::string value;
  int line = 0;  // 0: a default
};

const char* const kSections[] = {"server", "agent", "client"};

// Cuts a comment: '#' at the start or after a space or tab.
std::string_view without_comment(std::string_view line) {
  for (std::size_t i = 0; i < line.size(); ++i) {
    if (line[i] == '#' && (i == 0 || line[i - 1] == ' ' || line[i - 1] == '\t')) return line.substr(0, i);
  }
  return line;
}

// Calls `use(line number, line)` for each line without comment and outer blanks, if something is left.
void for_each_line(std::string_view text, const std::function<void(int, std::string_view)>& use) {
  int number = 0;
  while (!text.empty()) {
    const std::size_t end = text.find('\n');
    const std::string_view line = text.substr(0, end);
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    ++number;
    const std::string_view content = trim(without_comment(line));
    if (!content.empty()) use(number, content);
  }
}

class Reader {
 public:
  Reader(const std::string& file, std::vector<std::string>& problems) : file_(file), problems_(problems) {
    const std::size_t slash = file.rfind('/');
    if (slash != std::string::npos) directory_ = file.substr(0, slash + 1);
  }

  void read(std::string_view text) {
    if (const auto bad = find_invalid_utf8(text)) {
      int line = 1;
      for (std::size_t i = 0; i < *bad; ++i) line += text[i] == '\n' ? 1 : 0;
      report(line, "not valid UTF-8");
      return;
    }
    for_each_line(text, [&](int line, std::string_view content) { read_line(line, content); });
  }

  bool has_section(const std::string& section) const { return sections_.count(section) != 0; }

  void report(int line, const std::string& text) { problems_.push_back(file_ + ":" + std::to_string(line) + ": " + text); }

  const std::vector<Entry>& all(const std::string& name) { return entries_[{section_, name}]; }

  bool is_default(const std::string& name) { return all(name).size() == 1 && all(name).front().line == 0; }

  void enter(const std::string& section) {
    section_ = section;
    for (const ConfigField& field : config_fields()) {
      if (section != field.section || field.fallback == nullptr) continue;
      auto& entries = entries_[{section, field.name}];
      if (!entries.empty()) continue;
      std::string_view rest = field.fallback;  // values of a repeatable field are separated by ", "
      while (!rest.empty()) {
        const std::size_t comma = field.repeatable ? rest.find(", ") : std::string_view::npos;
        entries.push_back({std::string(rest.substr(0, comma)), 0});
        rest.remove_prefix(comma == std::string_view::npos ? rest.size() : comma + 2);
      }
    }
  }

  // Calls `use` for the value and reports what it throws together with the line.
  void with(const std::string& name, const std::function<void(const std::string&)>& use) {
    for (const Entry& entry : all(name)) {
      try {
        use(entry.value);
      } catch (const Error& problem) {
        report(entry.line, name + ": " + problem.what());
      }
    }
  }

  void require(const std::string& name) {
    if (all(name).empty()) report(sections_[section_], "section [" + section_ + "] needs a line '" + name + " = ...'");
  }

  void path(const std::string& name, std::string& target) {
    with(name, [&](const std::string& value) { target = value[0] == '/' ? value : directory_ + value; });
  }

  void number(const std::string& name, std::uint64_t low, std::uint64_t high, std::uint64_t& target) {
    with(name, [&](const std::string& value) {
      const auto result = parse_unsigned(value);
      if (!result || *result < low || *result > high) {
        fail(value, "a number from " + std::to_string(low) + " to " + std::to_string(high));
      }
      target = *result;
    });
  }

  void size(const std::string& name, std::uint64_t low, const char* low_text, std::uint64_t high, const char* high_text,
            const std::function<void(std::uint64_t)>& use) {
    with(name, [&](const std::string& value) {
      const auto result = parse_size(value);
      if (!result || *result < low || *result > high) {
        fail(value, std::string("a size from ") + low_text + " to " + high_text + ", for example 512K or 64M");
      }
      use(*result);
    });
  }

  void duration(const std::string& name, std::int64_t low, std::int64_t high, std::int64_t& target) {
    with(name, [&](const std::string& value) {
      const auto result = parse_milliseconds(value);
      if (!result || *result < static_cast<std::uint64_t>(low) || *result > static_cast<std::uint64_t>(high)) {
        fail(value, "a time from " + format_duration(low) + " to " + format_duration(high) + ", for example 500ms or 30s");
      }
      target = static_cast<std::int64_t>(*result);
    });
  }

  [[noreturn]] static void fail(const std::string& value, const std::string& expected) {
    throw Error(Status::usage, "'" + printable(value) + "' is not " + expected);
  }

 private:
  void read_line(int line, std::string_view content) {
    if (content.front() == '[') {
      if (content.back() != ']') return report(line, "expected ']' at the end of a section");
      current_ = std::string(trim(content.substr(1, content.size() - 2)));
      known_ = false;
      for (const char* section : kSections) known_ = known_ || current_ == section;
      if (!known_) return report(line, "unknown section [" + printable(current_) + "], expected [server], [agent] or [client]");
      if (!sections_.emplace(current_, line).second) report(line, "section [" + current_ + "] appears twice");
      return;
    }
    const std::size_t equal = content.find('=');
    if (equal == std::string_view::npos) return report(line, "expected 'name = value'");
    const std::string name(trim(content.substr(0, equal)));
    const std::string value(trim(content.substr(equal + 1)));
    if (sections_.empty() && current_.empty()) {
      return report(line, "'" + printable(name) + "' stands before the first section, expected [server], [agent] or [client]");
    }
    if (!known_) return;  // the section was reported
    std::vector<std::string> names;
    for (const ConfigField& field : config_fields()) {
      if (current_ != field.section) continue;
      if (name != field.name) {
        names.emplace_back(field.name);
        continue;
      }
      if (value.empty()) return report(line, "'" + name + "' has no value");
      auto& entries = entries_[{current_, name}];
      if (!entries.empty() && !field.repeatable) {
        return report(line, "'" + name + "' was already set in line " + std::to_string(entries.front().line));
      }
      entries.push_back({value, line});
      return;
    }
    const std::string hint = closest(name, names);
    report(line, "unknown name '" + printable(name) + "' in section [" + current_ + "]" +
                     (hint.empty() ? std::string() : ", did you mean '" + hint + "'?"));
  }

  std::string file_;
  std::vector<std::string>& problems_;
  std::string directory_;
  std::string current_;
  bool known_ = false;
  std::map<std::string, int> sections_;
  std::map<std::pair<std::string, std::string>, std::vector<Entry>> entries_;
  std::string section_;
};

Endpoint remote_endpoint(const std::string& value) {
  const Endpoint endpoint = parse_endpoint(value);
  if (endpoint.port == 0) throw Error(Status::usage, "address '" + value + "' needs a port that is not 0");
  return endpoint;
}

LogLevel log_level(const std::string& value) {
  if (value == "error") return LogLevel::error;
  if (value == "warning") return LogLevel::warning;
  if (value == "info") return LogLevel::info;
  if (value == "debug") return LogLevel::debug;
  Reader::fail(value, "one of error, warning, info, debug");
}

ServerConfig read_server(Reader& in) {
  ServerConfig config;
  in.enter("server");
  in.with("role", [&](const std::string& value) {
    if (value != "primary" && value != "follower") Reader::fail(value, "primary or follower");
    config.role = value == "primary" ? ServerRole::primary : ServerRole::follower;
  });
  in.with("primary", [&](const std::string& value) { config.primary = remote_endpoint(value); });
  in.require("store");
  in.path("store", config.store);
  in.with("listen", [&](const std::string& value) {
    const Endpoint endpoint = parse_endpoint(value);
    for (const Endpoint& other : config.listen) {
      if (other == endpoint && endpoint.port != 0) throw Error(Status::usage, "'" + value + "' appears twice");
    }
    config.listen.push_back(endpoint);
  });
  config.default_listen = in.all("listen").front().line == 0;
  in.path("key_file", config.key_file);
  in.number("max_connections", 1, 1000000, config.max_connections);
  in.size("max_environment_size", 1024, "1K", std::uint64_t{1} << 30, "1G", [&](std::uint64_t size) { config.max_environment_size = size; });
  in.number("history", 1, 1000000, config.history);
  in.duration("heartbeat", 100, 3600 * 1000, config.heartbeat);
  in.with("log_level", [&](const std::string& value) { config.log_level = log_level(value); });
  in.path("log_file", config.log_file);
  if (config.role == ServerRole::follower) {
    in.require("primary");
    in.require("key_file");
  } else {
    for (const char* name : {"primary", "key_file"}) {
      for (const Entry& entry : in.all(name)) in.report(entry.line, std::string("'") + name + "' is only for the role 'follower'");
    }
  }
  return config;
}

AgentConfig read_agent(Reader& in) {
  AgentConfig config;
  in.enter("agent");
  in.require("server");
  in.with("server", [&](const std::string& value) { config.servers.push_back(remote_endpoint(value)); });
  in.require("environment");
  in.with("environment", [&](const std::string& value) {
    const std::string problem = check_environment_name(value);
    if (!problem.empty()) throw Error(Status::usage, problem);
    config.environment = value;
  });
  in.require("key_file");
  in.path("key_file", config.key_file);
  in.with("name", [&](const std::string& value) {
    const std::string problem = check_plain_text("the name", value, kMaxAgentName);
    if (!problem.empty()) throw Error(Status::usage, problem);
    config.name = value;
  });
  in.path("shm_file", config.shm_file);
  in.path("cache_file", config.cache_file);
  // ENV in the two defaults stands for the name of the environment.
  if (in.is_default("shm_file")) config.shm_file.replace(config.shm_file.find("ENV"), 3, config.environment);
  if (in.is_default("cache_file")) config.cache_file.replace(config.cache_file.find("ENV"), 3, config.environment);
  in.size("shm_size", 1024, "1K", std::uint64_t{1} << 30, "1G", [&](std::uint64_t size) { config.shm_size = size; });
  in.with("shm_mode", [&](const std::string& value) {
    std::uint32_t mode = 0;
    bool valid = value.size() == 4 && value[0] == '0';
    for (const char c : value) {
      valid = valid && c >= '0' && c <= '7';
      mode = mode * 8 + static_cast<std::uint32_t>(c - '0');
    }
    if (!valid || (mode & 0600) != 0600 || (mode & 0133) != 0) {
      Reader::fail(value, "a file mode like 0640: readable and writable for the owner, not writable for others, not executable");
    }
    config.shm_mode = mode;
  });
  in.with("shm_group", [&](const std::string& value) { config.shm_group = value; });
  in.with("on_change", [&](const std::string& value) {
    if (value[0] != '/') Reader::fail(value, "the absolute path of a program");
    config.on_change = value;
  });
  in.duration("on_change_timeout", 100, 24 * 3600 * 1000, config.on_change_timeout);
  in.duration("takeover_delay", 0, 24 * 3600 * 1000, config.takeover_delay);
  in.with("log_level", [&](const std::string& value) { config.log_level = log_level(value); });
  in.path("log_file", config.log_file);
  return config;
}

ClientConfig read_client(Reader& in) {
  ClientConfig config;
  in.enter("client");
  in.with("server", [&](const std::string& value) { config.servers.push_back(remote_endpoint(value)); });
  in.path("key_file", config.key_file);
  return config;
}

}  // namespace

std::string Endpoint::text() const {
  const bool brackets = host.find(':') != std::string::npos;
  return (brackets ? "[" + host + "]" : host) + ":" + std::to_string(port);
}

Endpoint parse_endpoint(std::string_view text) {
  const std::string shown = "'" + printable(text) + "'";
  Endpoint result;
  std::string_view host = text;
  std::optional<std::string_view> port;
  if (!text.empty() && text.front() == '[') {
    const std::size_t end = text.find(']');
    if (end == std::string_view::npos) throw Error(Status::usage, "address " + shown + " has no ']'");
    host = text.substr(1, end - 1);
    const std::string_view rest = text.substr(end + 1);
    if (!rest.empty() && rest.front() != ':') throw Error(Status::usage, "address " + shown + " has text after ']'");
    if (!rest.empty()) port = rest.substr(1);
  } else {
    const std::size_t colon = text.find(':');
    if (colon != std::string_view::npos && text.find(':', colon + 1) != std::string_view::npos) {
      throw Error(Status::usage, "address " + shown + " has several colons; an IPv6 address needs brackets: [::1]:" + std::to_string(kDefaultPort));
    }
    host = text.substr(0, colon);
    if (colon != std::string_view::npos) port = text.substr(colon + 1);
  }
  if (host.empty() || host.size() > 253) throw Error(Status::usage, "address " + shown + " has no valid host");
  for (const char c : host) {
    if (static_cast<unsigned char>(c) <= ' ' || c == '/' || c == 0x7F) throw Error(Status::usage, "address " + shown + " has no valid host");
  }
  result.host = std::string(host);
  if (port) {
    const auto number = parse_unsigned(*port);
    if (!number || *number > 65535) throw Error(Status::usage, "address " + shown + " has no valid port, expected 0 to 65535");
    result.port = static_cast<std::uint16_t>(*number);
  }
  return result;
}

const std::vector<ConfigField>& config_fields() {
  static const std::vector<ConfigField> fields = {
      {"server", "role", "primary", false},
      {"server", "primary", nullptr, false},
      {"server", "store", nullptr, false},
      {"server", "listen", "127.0.0.1:20000, [::1]:20000", true},
      {"server", "key_file", nullptr, false},
      {"server", "max_connections", "10000", false},
      {"server", "max_environment_size", "64M", false},
      {"server", "history", "1000", false},
      {"server", "heartbeat", "15s", false},
      {"server", "log_level", "info", false},
      {"server", "log_file", nullptr, false},
      {"agent", "server", nullptr, true},
      {"agent", "environment", nullptr, false},
      {"agent", "key_file", nullptr, false},
      {"agent", "name", nullptr, false},
      {"agent", "shm_file", "/dev/shm/vitefa-ENV", false},
      {"agent", "shm_size", nullptr, false},
      {"agent", "shm_mode", "0640", false},
      {"agent", "shm_group", nullptr, false},
      {"agent", "cache_file", "/var/lib/vitefa/ENV.cache", false},
      {"agent", "on_change", nullptr, false},
      {"agent", "on_change_timeout", "30s", false},
      {"agent", "takeover_delay", "60s", false},
      {"agent", "log_level", "info", false},
      {"agent", "log_file", nullptr, false},
      {"client", "server", "127.0.0.1:20000", true},
      {"client", "key_file", nullptr, false},
  };
  return fields;
}

Config parse_config(std::string_view text, const std::string& file, std::vector<std::string>& problems) {
  Config config;
  Reader reader(file, problems);
  reader.read(text);
  if (reader.has_section("server")) config.server = read_server(reader);
  if (reader.has_section("agent")) config.agent = read_agent(reader);
  if (reader.has_section("client")) config.client = read_client(reader);
  return config;
}

KeyFile parse_key_file(std::string_view text, const std::string& file) {
  KeyFile key;
  for_each_line(text, [&](int line, std::string_view content) {
    const std::string place = file + ":" + std::to_string(line) + ": ";
    const std::size_t equal = content.find('=');
    const std::string_view name = trim(content.substr(0, equal));
    const std::string_view value = equal == std::string_view::npos ? std::string_view() : trim(content.substr(equal + 1));
    // The line itself is not repeated in a message: it may be the secret.
    if (name == "name" && key.name.empty()) {
      if (const std::string problem = check_key_name(value); !problem.empty()) throw Error(Status::usage, place + problem);
      key.name = std::string(value);
    } else if (name == "secret" && key.secret.empty()) {
      const auto secret = from_hex(value);
      if (!secret || secret->size() < kMinSecret || secret->size() > kMaxSecret) {
        throw Error(Status::usage, place + "the secret is not a text of " + std::to_string(2 * kMinSecret) + " to " +
                                       std::to_string(2 * kMaxSecret) + " hexadecimal digits");
      }
      key.secret = *secret;
    } else {
      throw Error(Status::usage, place + "expected one line 'name = ...' and one line 'secret = ...'");
    }
  });
  if (key.name.empty() || key.secret.empty()) throw Error(Status::usage, file + ": this is not a complete key file");
  return key;
}

std::string format_key_file(const KeyFile& key) {
  return "# vitefa key. Whoever can read this file can use the key.\nname = " + key.name + "\nsecret = " + to_hex(key.secret) + "\n";
}

}  // namespace vitefa
