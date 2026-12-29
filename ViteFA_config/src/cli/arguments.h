#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace vitefa {

struct Arguments;

struct Command {
  const char* name;       // "env add"
  const char* arguments;  // "ENV"
  std::size_t least;      // number of arguments
  std::size_t most;
  std::vector<const char*> options;  // without the ones that every command has
  const char* summary;
  const char* details;
  int (*run)(const Arguments&);
};

const std::vector<Command>& commands();

struct Arguments {
  const Command* command = nullptr;
  std::vector<std::string> values;
  std::map<std::string, std::vector<std::string>> options;

  bool has(const std::string& option) const { return options.count(option) != 0; }
  std::optional<std::string> get(const std::string& option) const;
  std::vector<std::string> all(const std::string& option) const;
  std::uint64_t number(const std::string& option, std::uint64_t least) const;  // throws Error(usage)
  bool verbose() const { return has("verbose"); }
  bool json() const { return has("json"); }
  bool local() const { return has("local"); }
};

// Throws Error(usage) with one line that says what is wrong. The command is null for help and version.
Arguments parse_arguments(const std::vector<std::string>& words);

std::string general_help();
std::string command_help(const Command& command);

// Implementations, by file.
int run_init(const Arguments&);  // services.cpp
int run_server(const Arguments&);
int run_agent(const Arguments&);
int run_check_config(const Arguments&);
int run_promote(const Arguments&);
int run_env_add(const Arguments&);  // administration.cpp
int run_env_delete(const Arguments&);
int run_env_list(const Arguments&);
int run_env_show(const Arguments&);
int run_set(const Arguments&);
int run_get(const Arguments&);
int run_list(const Arguments&);
int run_delete(const Arguments&);
int run_watch(const Arguments&);
int run_export(const Arguments&);
int run_diff(const Arguments&);
int run_apply(const Arguments&);
int run_history(const Arguments&);
int run_rollback(const Arguments&);
int run_agents(const Arguments&);
int run_status(const Arguments&);
int run_key_add(const Arguments&);
int run_key_list(const Arguments&);
int run_key_delete(const Arguments&);
int run_read(const Arguments&);  // read.cpp

}  // namespace vitefa
