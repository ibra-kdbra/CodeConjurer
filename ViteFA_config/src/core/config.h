#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/limits.h"
#include "core/records.h"

namespace vitefa {

struct Endpoint {
  std::string host;  // without brackets
  std::uint16_t port = kDefaultPort;

  std::string text() const;
  bool operator==(const Endpoint& other) const { return host == other.host && port == other.port; }
};

// "host", "host:port", "192.0.2.1:port", "[2001:db8::1]:port". Throws Error(usage).
Endpoint parse_endpoint(std::string_view text);

enum class LogLevel { error, warning, info, debug };

struct ServerConfig {
  ServerRole role = ServerRole::primary;
  std::optional<Endpoint> primary;
  std::string store;
  std::vector<Endpoint> listen;
  bool default_listen = false;  // the file has no line for it
  std::string key_file;
  std::uint64_t max_connections = 0;
  std::uint64_t max_environment_size = 0;
  std::uint64_t history = 0;
  std::int64_t heartbeat = 0;  // milliseconds
  LogLevel log_level = LogLevel::info;
  std::string log_file;
};

struct AgentConfig {
  std::vector<Endpoint> servers;
  std::string environment;
  std::string key_file;
  std::string name;  // empty: host name
  std::string shm_file;
  std::optional<std::uint64_t> shm_size;
  std::uint32_t shm_mode = 0;
  std::string shm_group;
  std::string cache_file;
  std::string on_change;
  std::int64_t on_change_timeout = 0;
  std::int64_t takeover_delay = 0;
  LogLevel log_level = LogLevel::info;
  std::string log_file;
};

struct ClientConfig {
  std::vector<Endpoint> servers;
  std::string key_file;
};

struct Config {
  std::optional<ServerConfig> server;
  std::optional<AgentConfig> agent;
  std::optional<ClientConfig> client;
};

// One row for every name that may stand in a file. The documentation is compared with this table by a test.
struct ConfigField {
  const char* section;
  const char* name;
  const char* fallback;  // null: no default
  bool repeatable;
};
const std::vector<ConfigField>& config_fields();

// Reads the whole text and collects all problems as "FILE:LINE: text". A section is only returned if the file has it.
// Relative paths are taken from the directory of the file.
Config parse_config(std::string_view text, const std::string& file, std::vector<std::string>& problems);

// A key file has the lines "name = ..." and "secret = ...". Throws Error(usage).
struct KeyFile {
  std::string name;
  std::string secret;
};
KeyFile parse_key_file(std::string_view text, const std::string& file);
std::string format_key_file(const KeyFile& key);

}  // namespace vitefa
