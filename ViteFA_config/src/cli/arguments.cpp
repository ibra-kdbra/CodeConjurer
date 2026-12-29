#include "cli/arguments.h"

#include <algorithm>
#include <cstdint>

#include "core/error.h"
#include "core/text.h"

namespace vitefa {
namespace {

struct Option {
  const char* name;
  const char* value;  // null: a switch
  bool repeatable;
  const char* help;
};

const std::vector<Option>& options() {
  static const std::vector<Option> list = {
      {"server", "HOST:PORT", true, "server to ask; can be repeated, the first one that answers is used"},
      {"key", "FILE", false, "key file"},
      {"config", "FILE", false, "configuration file"},
      {"json", nullptr, false, "print one JSON document with exact values"},
      {"local", nullptr, false, "show times in local time with offset instead of UTC"},
      {"verbose", nullptr, false, "-v; say what was done"},
      {"help", nullptr, false, "-h; explain the command"},
      {"version", nullptr, false, "print the version"},
      {"name", "NAME", false, "name of the new server"},
      {"store", "DIR", false, "directory of the store"},
      {"yes", nullptr, false, "do it without a question"},
      {"role", "ROLE", false, "admin, reader, agent or follower"},
      {"env", "ENV", true, "environment; 'key add' accepts several"},
      {"output", "FILE", false, "write to this file"},
      {"force", nullptr, false, "delete the environment with all of its settings"},
      {"type", "TYPE", false, "string (default), json, list or map"},
      {"if-revision", "N", false, "only if the setting has this revision now; 0: only if it does not exist"},
      {"comment", "TEXT", false, "text for the history"},
      {"file", "FILE", false, "take the value from this file, '-' is standard input"},
      {"raw", nullptr, false, "exactly the bytes of the value, without a line break at the end"},
      {"long", nullptr, false, "show type, revision, times and administrator, too"},
      {"match", "PATTERN", false, "only names that match; '*' stands for any text, '?' for one character"},
      {"limit", "N", false, "at most so many, 1 or more"},
      {"names", nullptr, false, "only the names"},
      {"prune", nullptr, false, "delete settings that are not in the file"},
      {"dry-run", nullptr, false, "only show what would change"},
      {"to", "N", false, "revision to go back to"},
      {"shm", "FILE", false, "shared memory file of the agent"},
      {"all", nullptr, false, "all settings"},
      {"state", nullptr, false, "environment, revision and last contact with a server"},
  };
  return list;
}

const Option* find_option(const std::string& name) {
  for (const Option& option : options()) {
    if (name == option.name) return &option;
  }
  return nullptr;
}

#define VITEFA_CONNECTION "server", "key", "config"

}  // namespace

const std::vector<Command>& commands() {
  static const std::vector<Command> list = {
      {"init", "DIR", 1, 1, {"name"}, "create the store of a new primary",
       "Creates the directory, or uses it if it is empty. The key of the first administrator is written to DIR/admin.key.\n"
       "The option --name is required.",
       run_init},
      {"server", "", 0, 0, {"config"}, "run a primary or follower",
       "Stays in the foreground and prints 'ready, listening on ADDRESS' when everything is open. SIGTERM and SIGINT end it,\n"
       "SIGHUP reads the configuration again and reopens the log file. The option --config is required.",
       run_server},
      {"agent", "", 0, 0, {"config"}, "run an agent",
       "Stays in the foreground and prints 'ready, ...' when the last known state is in the shared memory. SIGTERM and SIGINT\n"
       "end it, SIGHUP reads the configuration again and reopens the log file. The option --config is required.",
       run_agent},
      {"check-config", "FILE", 1, 1, {}, "check a configuration file and start nothing",
       "Reports every problem with its line. The file may have the sections [server], [agent] and [client].", run_check_config},
      {"promote", "", 0, 0, {"store", "yes"}, "turn the store of a stopped follower into that of a primary",
       "Changes that the follower had not received from the old primary are lost. The old primary must not be started again\n"
       "with its old store. The options --store and --yes are required.",
       run_promote},
      {"env add", "ENV", 1, 1, {VITEFA_CONNECTION}, "create an environment",
       "Names have 1 to 128 letters, digits, '.', '_' and '-' and do not start with '-' or '.'.", run_env_add},
      {"env delete", "ENV", 1, 1, {VITEFA_CONNECTION, "force"}, "delete an environment", "Is refused while there are settings, unless --force is given.",
       run_env_delete},
      {"env list", "", 0, 0, {VITEFA_CONNECTION, "json"}, "list the environments", "", run_env_list},
      {"env show", "ENV", 1, 1, {VITEFA_CONNECTION, "json", "local"}, "show revision, size and times of an environment", "", run_env_show},
      {"set", "ENV NAME [VALUE]", 2, 3, {VITEFA_CONNECTION, "type", "file", "if-revision", "comment"}, "create or change a setting",
       "The value is stored byte for byte. Without --type it is text, whatever it looks like. For json, list and map it is\n"
       "checked first. Write '--' before a value that starts with '-'.",
       run_set},
      {"get", "ENV NAME", 2, 2, {VITEFA_CONNECTION, "raw", "long", "json", "local"}, "show one setting",
       "Prints the value and a line break. On a terminal control characters are shown as \\n, \\t or \\x1b.", run_get},
      {"list", "ENV", 1, 1, {VITEFA_CONNECTION, "match", "limit", "names", "json", "local"}, "list the settings, one in each line",
       "Control characters in values are shown as \\n, \\t or \\x1b; --json shows exact values.", run_list},
      {"delete", "ENV NAME", 2, 2, {VITEFA_CONNECTION, "if-revision", "comment"}, "delete a setting", "", run_delete},
      {"watch", "ENV [NAME]", 1, 2, {VITEFA_CONNECTION, "json", "local"}, "print every change from now on", "Ctrl-C ends it (status 130).",
       run_watch},
      {"export", "ENV", 1, 1, {VITEFA_CONNECTION, "output", "json"}, "print all settings as a JSON document",
       "The same settings always give the same bytes. The document can be used for 'diff' and 'apply'.", run_export},
      {"diff", "ENV FILE", 2, 2, {VITEFA_CONNECTION, "prune", "json"}, "show what 'apply' would change", "Status 0: nothing, 1: there are differences.",
       run_diff},
      {"apply", "ENV FILE", 2, 2, {VITEFA_CONNECTION, "prune", "dry-run", "comment", "json"}, "take over the settings of an exported file in one revision",
       "Settings that are not in the file stay, unless --prune is given.", run_apply},
      {"history", "ENV [NAME]", 1, 2, {VITEFA_CONNECTION, "limit", "json", "local"}, "show the last changes, newest first", "", run_history},
      {"rollback", "ENV", 1, 1, {VITEFA_CONNECTION, "to", "comment"}, "restore the state of an earlier revision",
       "Makes a new revision with the old settings. The option --to is required.", run_rollback},
      {"agents", "[ENV]", 0, 1, {VITEFA_CONNECTION, "json", "local"}, "list the agents that are connected to this server", "", run_agents},
      {"status", "", 0, 0, {VITEFA_CONNECTION, "json", "local"}, "show the state of the server", "", run_status},
      {"key add", "NAME", 1, 1, {VITEFA_CONNECTION, "role", "env", "output"}, "create a key",
       "Writes the key to NAME.key, or to the file of --output, readable for the owner only. Keys for readers and agents can be\n"
       "limited to environments with --env. The option --role is required.",
       run_key_add},
      {"key list", "", 0, 0, {VITEFA_CONNECTION, "json", "local"}, "list the keys without their secrets", "", run_key_list},
      {"key delete", "NAME", 1, 1, {VITEFA_CONNECTION}, "delete a key and end its connections", "", run_key_delete},
      {"read", "[NAME]", 0, 1, {"shm", "env", "all", "state", "raw", "json", "local"}, "read from the shared memory of this machine",
       "Needs no server and no key. Without --shm or --env the machine must have exactly one agent.", run_read},
  };
  return list;
}

std::optional<std::string> Arguments::get(const std::string& option) const {
  const auto found = options.find(option);
  return found == options.end() ? std::nullopt : std::optional<std::string>(found->second.front());
}

std::vector<std::string> Arguments::all(const std::string& option) const {
  const auto found = options.find(option);
  return found == options.end() ? std::vector<std::string>{} : found->second;
}

std::uint64_t Arguments::number(const std::string& option, std::uint64_t least) const {
  const std::string text = get(option).value_or("");
  const auto value = parse_unsigned(text);
  if (!value || *value < least) {
    throw Error(Status::usage, "option --" + option + ": '" + printable(text) + "' is not a whole number of at least " + std::to_string(least));
  }
  return *value;
}

Arguments parse_arguments(const std::vector<std::string>& words) {
  Arguments result;
  std::vector<std::string> values;
  bool only_values = false;
  std::vector<std::string> all_names;
  for (const Option& option : options()) all_names.push_back(std::string("--") + option.name);

  for (std::size_t i = 0; i < words.size(); ++i) {
    const std::string& word = words[i];
    if (only_values || word.size() < 2 || word[0] != '-') {
      values.push_back(word);
      continue;
    }
    if (word == "--") {
      only_values = true;
      continue;
    }
    std::string name;
    std::optional<std::string> value;
    if (word == "-v") {
      name = "verbose";
    } else if (word == "-h") {
      name = "help";
    } else if (starts_with(word, "--")) {
      const std::size_t equal = word.find('=');
      name = word.substr(2, equal == std::string::npos ? equal : equal - 2);
      if (equal != std::string::npos) value = word.substr(equal + 1);
    }
    const Option* option = find_option(name);
    if (option == nullptr) {
      const std::string hint = closest(word.substr(0, word.find('=')), all_names);
      throw Error(Status::usage, "unknown option '" + printable(word) + "'" +
                                     (hint.empty() || word[1] != '-' ? "; write '--' before a value that starts with '-'" : ", did you mean '" + hint + "'?"));
    }
    if (option->value == nullptr) {
      if (value) throw Error(Status::usage, "option --" + name + " takes no value");
      result.options[name] = {""};
      continue;
    }
    if (!value) {
      if (i + 1 == words.size()) throw Error(Status::usage, "option --" + name + " needs a value: " + option->value);
      value = words[++i];
    }
    auto& list = result.options[name];
    if (!list.empty() && !option->repeatable) throw Error(Status::usage, "option --" + name + " is given twice");
    list.push_back(*value);
  }

  if (values.empty() || values[0] == "help") {
    result.values = std::move(values);
    return result;
  }
  std::size_t used = 1;
  std::string name = values[0];
  if ((name == "env" || name == "key") && values.size() > 1) {
    name += " " + values[1];
    used = 2;
  }
  std::vector<std::string> names;
  for (const Command& command : commands()) {
    names.emplace_back(command.name);
    if (name == command.name) result.command = &command;
  }
  if (result.command == nullptr) {
    if (values[0] == "env") throw Error(Status::usage, "'env' needs one of: add, delete, list, show");
    if (values[0] == "key") throw Error(Status::usage, "'key' needs one of: add, list, delete");
    const std::string hint = closest(name, names);
    throw Error(Status::usage, "unknown command '" + printable(name) + "'" + (hint.empty() ? ", see: vitefa help" : ", did you mean '" + hint + "'?"));
  }
  const Command& command = *result.command;
  result.values.assign(values.begin() + static_cast<std::ptrdiff_t>(used), values.end());
  if (result.has("help")) return result;
  for (const auto& entry : result.options) {
    if (entry.first == "verbose") continue;
    const bool known = std::any_of(command.options.begin(), command.options.end(), [&](const char* option) { return entry.first == option; });
    if (!known) throw Error(Status::usage, "option --" + entry.first + " does not belong to '" + name + "', see: vitefa help " + name);
  }
  const std::string usage = "; usage: vitefa " + name + (command.arguments[0] != '\0' ? " " : "") + command.arguments;
  if (result.values.size() < command.least) throw Error(Status::usage, "'" + name + "' needs more arguments" + usage);
  if (result.values.size() > command.most) {
    throw Error(Status::usage, "'" + printable(result.values[command.most]) + "' is one argument too many" + usage);
  }
  return result;
}

std::string general_help() {
  std::string text =
      "vitefa keeps settings in one place and brings them into the shared memory of many machines.\n\n"
      "Usage: vitefa COMMAND [ARGUMENTS] [OPTIONS]\n\n";
  for (const Command& command : commands()) {
    std::string line = std::string("  ") + command.name + (command.arguments[0] != '\0' ? " " : "") + command.arguments;
    line.resize(std::max<std::size_t>(line.size() + 2, 24), ' ');
    text += line + command.summary + "\n";
  }
  text +=
      "\n'vitefa help COMMAND' explains a command. Without --server and --key the connection data comes from the variables\n"
      "VITEFA_SERVER and VITEFA_KEY_FILE, the file of --config, $XDG_CONFIG_HOME/vitefa/client.conf or /etc/vitefa/client.conf.\n\n"
      "Exit status: 0 done, 1 refused or failed, 2 wrong usage, 3 something does not exist, 4 --if-revision does not match,\n"
      "5 no server can be reached or the connection was lost, 6 the key is wrong or has no permission.\n";
  return text;
}

std::string command_help(const Command& command) {
  std::string text = std::string("Usage: vitefa ") + command.name + (command.arguments[0] != '\0' ? " " : "") + command.arguments +
                     " [OPTIONS]\n\n" + command.name + ": " + command.summary + "\n";
  if (command.details[0] != '\0') text += std::string("\n") + command.details + "\n";
  text += "\nOptions:\n";
  std::vector<const char*> names = command.options;
  names.push_back("verbose");
  names.push_back("help");
  for (const char* name : names) {
    const Option& option = *find_option(name);
    std::string line = std::string("  --") + option.name + (option.value != nullptr ? std::string(" ") + option.value : "");
    line.resize(std::max<std::size_t>(line.size() + 2, 24), ' ');
    text += line + option.help + "\n";
  }
  return text;
}

}  // namespace vitefa
