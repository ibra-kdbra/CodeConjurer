#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <iostream>

#include "cli/arguments.h"
#include "cli/client.h"
#include "cli/format.h"
#include "core/json.h"
#include "core/text.h"

namespace vitefa {
namespace {

constexpr std::uint64_t kLargestDocument = std::uint64_t{1} << 30;

const std::string& environment_of(const Arguments& arguments) {
  const std::string& name = arguments.values.at(0);
  const std::string problem = check_environment_name(name);
  if (!problem.empty()) throw Error(Status::usage, problem);
  return name;
}

const std::string& setting_of(const Arguments& arguments) {
  const std::string& name = arguments.values.at(1);
  const std::string problem = check_setting_name(name);
  if (!problem.empty()) throw Error(Status::usage, problem);
  return name;
}

std::string comment_of(const Arguments& arguments) {
  const std::string comment = arguments.get("comment").value_or("");
  const std::string problem = check_plain_text("comment", comment, kMaxComment);
  if (!problem.empty()) throw Error(Status::usage, problem);
  return comment;
}

std::string read_input(const std::string& path, std::uint64_t limit) {
  return path == "-" ? read_all(STDIN_FILENO, "standard input", limit, Status::usage) : read_file(path, limit, Status::usage);
}

void say(const Arguments& arguments, const std::string& text) {
  if (arguments.verbose()) std::cerr << text << "\n";
}

void print(const std::string& text) {
  Output out;
  out << text;
  out.flush();
}

int send_change(const Arguments& arguments, const ChangeRequest& request, const std::string& what) {
  Client client(arguments);
  const Done done = client.ask<Done>(MessageKind::change, request, MessageKind::done, true);
  say(arguments, done.changed ? what + " is now revision " + std::to_string(done.revision) : "unchanged");
  return 0;
}

// Columns with two spaces in between; the last one is not filled up.
std::string table(const std::vector<std::vector<std::string>>& rows) {
  std::vector<std::size_t> widths;
  for (const auto& row : rows) {
    widths.resize(std::max(widths.size(), row.size()));
    for (std::size_t i = 0; i < row.size(); ++i) widths[i] = std::max(widths[i], row[i].size());
  }
  std::string text;
  for (const auto& row : rows) {
    for (std::size_t i = 0; i < row.size(); ++i) {
      text += row[i];
      if (i + 1 < row.size()) text += std::string(widths[i] - row[i].size() + 2, ' ');
    }
    text += "\n";
  }
  return text;
}

const char* state_text(const AgentLine& agent) {
  if (agent.state == AgentState::no_environment) return "no environment";
  if (agent.state == AgentState::too_small) return "too small";
  return agent.behind ? "behind" : "ok";
}

CommitLine ask_difference(Client& client, ChangeRequest request) {
  request.only_show = true;
  CommitList list = client.ask<CommitList>(MessageKind::change, request, MessageKind::commits);
  if (list.commits.size() != 1) throw Error(Status::refused, "the server sent an answer that can not be understood");
  return std::move(list.commits.front());
}

void print_difference(const Arguments& arguments, const std::string& environment, const CommitLine& line) {
  Output out;
  if (arguments.json()) {
    out << json_object({{"environment", json_quote(environment)},
                        {"revision", std::to_string(line.revision)},
                        {"settings", json_list(line.changes, json_change)}})
        << "\n";
  } else {
    for (const ChangeLine& change : line.changes) out << text_difference(change) << "\n";
  }
  out.flush();
}

ChangeRequest document_request(const Arguments& arguments) {
  ChangeRequest request;
  request.environment = environment_of(arguments);
  request.prune = arguments.has("prune");
  request.comment = comment_of(arguments);
  const std::string& path = arguments.values.at(1);
  request.edits = read_document(read_input(path, kLargestDocument), path == "-" ? "standard input" : path);
  return request;
}

}  // namespace

int run_env_add(const Arguments& arguments) {
  const std::string& name = environment_of(arguments);
  Client(arguments).ask<Done>(MessageKind::add_environment, NameRequest{name, "", false}, MessageKind::done, true);
  say(arguments, "created environment " + name);
  return 0;
}

int run_env_delete(const Arguments& arguments) {
  const std::string& name = environment_of(arguments);
  Client(arguments).ask<Done>(MessageKind::remove_environment, NameRequest{name, "", arguments.has("force")}, MessageKind::done, true);
  say(arguments, "deleted environment " + name);
  return 0;
}

int run_env_list(const Arguments& arguments) {
  const auto list = Client(arguments).ask<EnvironmentList>(MessageKind::list_environments, NameRequest{}, MessageKind::environments);
  std::string text;
  if (arguments.json()) {
    text = json_object({{"environments", json_list(list.names, [](const std::string& name) { return json_quote(name); })}}) + "\n";
  } else {
    for (const std::string& name : list.names) text += name + "\n";
  }
  print(text);
  return 0;
}

int run_env_show(const Arguments& arguments) {
  const auto info = Client(arguments).ask<EnvironmentInfo>(MessageKind::show_environment, NameRequest{environment_of(arguments), "", false},
                                                           MessageKind::environment);
  if (arguments.json()) {
    print(json_environment(info, arguments.local()) + "\n");
  } else {
    print("name: " + info.name + "\nrevision: " + std::to_string(info.revision) + "\noldest revision for rollback: " +
          std::to_string(info.oldest_revision) + "\nsettings: " + std::to_string(info.settings) + "\nbytes: " + std::to_string(info.bytes) +
          "\ncreated: " + format_time(info.created, arguments.local()) + "\nchanged: " + format_time(info.changed, arguments.local()) + "\n");
  }
  return 0;
}

int run_set(const Arguments& arguments) {
  ChangeRequest request;
  request.environment = environment_of(arguments);
  request.comment = comment_of(arguments);
  Edit edit;
  edit.name = setting_of(arguments);
  const std::string type = arguments.get("type").value_or("string");
  const auto known = parse_type(type);
  if (!known) throw Error(Status::usage, "unknown type '" + printable(type) + "', expected string, json, list or map");
  edit.type = *known;
  const auto file = arguments.get("file");
  if (file && arguments.values.size() == 3) throw Error(Status::usage, "'set' takes a value or --file, not both");
  if (!file && arguments.values.size() < 3) throw Error(Status::usage, "'set' needs a value or --file; usage: vitefa set ENV NAME VALUE");
  // Far more than a value may have, so that the message can tell its size in the usual cases.
  edit.value = file ? read_input(*file, std::uint64_t{16} << 20) : arguments.values[2];
  if (arguments.has("if-revision")) edit.if_revision = arguments.number("if-revision", 0);
  require_value(edit.name, edit.type, edit.value);
  const std::string what = request.environment + "/" + edit.name;
  request.edits.push_back(std::move(edit));
  return send_change(arguments, request, what);
}

int run_delete(const Arguments& arguments) {
  ChangeRequest request;
  request.environment = environment_of(arguments);
  request.comment = comment_of(arguments);
  Edit edit;
  edit.name = setting_of(arguments);
  edit.remove = true;
  if (arguments.has("if-revision")) edit.if_revision = arguments.number("if-revision", 0);
  request.edits.push_back(edit);
  return send_change(arguments, request, "deleted " + request.environment + "/" + edit.name + ", the environment");
}

int run_get(const Arguments& arguments) {
  const std::string& environment = environment_of(arguments);
  if (static_cast<int>(arguments.has("raw")) + static_cast<int>(arguments.has("long")) + static_cast<int>(arguments.json()) > 1) {
    throw Error(Status::usage, "only one of --raw, --long and --json can be used");
  }
  const auto list = Client(arguments).ask<SettingList>(MessageKind::get, NameRequest{environment, setting_of(arguments), false}, MessageKind::settings);
  if (list.settings.size() != 1) throw Error(Status::refused, "the server sent an answer that can not be understood");
  const Setting& setting = list.settings.front();
  if (arguments.json()) {
    print(json_setting(setting, arguments.local()) + "\n");
  } else if (arguments.has("long")) {
    print("name: " + setting.name + "\ntype: " + type_name(setting.type) + "\nrevision: " + std::to_string(setting.revision) + "\ncreated: " +
          format_time(setting.created, arguments.local()) + "\nchanged: " + format_time(setting.changed, arguments.local()) +
          "\nadministrator: " + setting.admin + "\nvalue: " + printable(setting.value) + "\n");
  } else if (arguments.has("raw")) {
    print(setting.value);
  } else {
    print((Output::is_terminal() ? printable(setting.value) : setting.value) + "\n");
  }
  return 0;
}

int run_list(const Arguments& arguments) {
  ListRequest request;
  request.environment = environment_of(arguments);
  request.pattern = arguments.get("match").value_or("");
  if (arguments.has("match") && request.pattern.empty()) throw Error(Status::usage, "option --match needs a pattern that is not empty");
  if (const auto bad = find_invalid_utf8(request.pattern)) throw Error(Status::usage, "the pattern is not valid UTF-8");
  if (arguments.has("limit")) request.limit = arguments.number("limit", 1);
  request.names_only = arguments.has("names");
  const auto list = Client(arguments).ask<SettingList>(MessageKind::list, request, MessageKind::settings);
  Output out;
  if (arguments.json()) {
    out << "{\"environment\": " << json_quote(request.environment) << ", \"revision\": " << std::to_string(list.revision) << ", \"settings\": [";
    bool first = true;
    for (const Setting& setting : list.settings) {
      if (!first) out << ", ";
      first = false;
      out << (request.names_only ? json_object({{"name", json_quote(setting.name)}}) : json_setting(setting, arguments.local()));
    }
    out << "]}\n";
  } else {
    for (const Setting& setting : list.settings) {
      out << setting.name;
      if (!request.names_only) out << " = " << printable(setting.value);
      out << "\n";
    }
  }
  out.flush();
  return 0;
}

int run_watch(const Arguments& arguments) {
  const std::string& environment = environment_of(arguments);
  const std::string name = arguments.values.size() > 1 ? setting_of(arguments) : "";
  Client client(arguments);
  client.connect();  // Ctrl-C ends the program as usual until there is something to watch
  const SignalWatch signals(client.loop(), {SIGINT}, [&](int) { client.interrupt(); });
  const Done start = client.ask<Done>(MessageKind::watch, NameRequest{environment, name, false}, MessageKind::done);
  say(arguments, "watching " + environment + " from revision " + std::to_string(start.revision));
  Output out;
  while (const auto content = client.next(MessageKind::commits)) {
    CommitList list;
    if (!decode(*content, list)) throw Error(Status::refused, "the server sent a message that can not be understood");
    for (const CommitLine& commit : list.commits) {
      out << (arguments.json() ? json_commit(commit, arguments.local()) + "\n" : text_commit(commit, arguments.local()));
    }
    out.flush();
  }
  return 128 + SIGINT;
}

int run_export(const Arguments& arguments) {
  ListRequest request;
  request.environment = environment_of(arguments);
  const auto list = Client(arguments).ask<SettingList>(MessageKind::list, request, MessageKind::settings);
  const std::string document = export_document(request.environment, list.settings);
  const auto path = arguments.get("output");
  if (!path) {
    print(document);
    return 0;
  }
  // Written in place and not through a second file: the target may be a link or a device.
  const Fd file(::open(path->c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
  if (!file) throw Error(Status::refused, "cannot open '" + *path + "': " + error_text(errno));
  try {
    write_all(file.get(), document, *path);
  } catch (const StorageError& problem) {
    throw Error(Status::refused, problem.what());
  }
  return 0;
}

int run_diff(const Arguments& arguments) {
  const ChangeRequest request = document_request(arguments);
  Client client(arguments);
  const CommitLine line = ask_difference(client, request);
  print_difference(arguments, request.environment, line);
  return line.changes.empty() ? 0 : 1;
}

int run_apply(const Arguments& arguments) {
  const ChangeRequest request = document_request(arguments);
  if (arguments.json() && !arguments.has("dry-run")) throw Error(Status::usage, "'apply' prints only with --dry-run, so --json needs it");
  if (!arguments.has("dry-run")) return send_change(arguments, request, request.environment);
  Client client(arguments);
  print_difference(arguments, request.environment, ask_difference(client, request));
  return 0;
}

int run_history(const Arguments& arguments) {
  HistoryRequest request;
  request.environment = environment_of(arguments);
  if (arguments.values.size() > 1) request.name = setting_of(arguments);
  if (arguments.has("limit")) request.limit = arguments.number("limit", 1);
  const auto list = Client(arguments).ask<CommitList>(MessageKind::history, request, MessageKind::commits);
  Output out;
  if (arguments.json()) {
    out << json_object({{"environment", json_quote(request.environment)},
                        {"changes", json_list(list.commits, [&](const CommitLine& commit) { return json_commit(commit, arguments.local()); })}})
        << "\n";
  } else {
    for (const CommitLine& commit : list.commits) out << text_commit(commit, arguments.local());
  }
  out.flush();
  return 0;
}

int run_rollback(const Arguments& arguments) {
  RollbackRequest request;
  request.environment = environment_of(arguments);
  request.comment = comment_of(arguments);
  if (!arguments.has("to")) throw Error(Status::usage, "'rollback' needs the option --to N");
  request.revision = arguments.number("to", 0);
  const Done done = Client(arguments).ask<Done>(MessageKind::rollback, request, MessageKind::done, true);
  say(arguments, done.changed ? request.environment + " is now revision " + std::to_string(done.revision) : "unchanged");
  return 0;
}

int run_agents(const Arguments& arguments) {
  const std::string environment = arguments.values.empty() ? "" : environment_of(arguments);
  const auto list = Client(arguments).ask<AgentList>(MessageKind::list_agents, NameRequest{environment, "", false}, MessageKind::agents);
  if (arguments.json()) {
    print(json_object({{"agents", json_list(list.agents, [&](const AgentLine& agent) {
                          return json_object({{"name", json_quote(agent.name)},
                                              {"address", json_quote(agent.address)},
                                              {"environment", json_quote(agent.environment)},
                                              {"revision", std::to_string(agent.revision)},
                                              {"since", json_quote(format_time(agent.since, arguments.local()))},
                                              {"state", json_quote(state_text(agent))}});
                        })}}) +
          "\n");
    return 0;
  }
  std::vector<std::vector<std::string>> rows;
  for (const AgentLine& agent : list.agents) {
    rows.push_back({agent.name, agent.address, agent.environment, std::to_string(agent.revision), format_time(agent.since, arguments.local()),
                    state_text(agent)});
  }
  print(table(rows));
  return 0;
}

int run_status(const Arguments& arguments) {
  const auto status = Client(arguments).ask<ServerStatus>(MessageKind::status, NameRequest{}, MessageKind::server_status);
  const bool follower = status.role == ServerRole::follower;
  const std::string contact = status.primary_contact == 0 ? "never" : format_time(status.primary_contact, arguments.local());
  if (arguments.json()) {
    const std::string primary = !follower ? "null"
                                          : json_object({{"address", json_quote(status.primary)},
                                                         {"connected", json_bool(status.primary_connected)},
                                                         {"records_behind", std::to_string(status.records_behind)},
                                                         {"last_contact", status.primary_contact == 0 ? "null" : json_quote(contact)}});
    print(json_object({{"name", json_quote(status.name)},
                       {"role", json_quote(follower ? "follower" : "primary")},
                       {"version", json_quote(status.version)},
                       {"uptime_seconds", std::to_string(status.uptime / 1000)},
                       {"connections", std::to_string(status.connections)},
                       {"primary", primary},
                       {"environments",
                        json_list(status.environments, [&](const EnvironmentInfo& info) { return json_environment(info, arguments.local()); })}}) +
          "\n");
    return 0;
  }
  std::string text = "name: " + status.name + "\nrole: " + (follower ? "follower" : "primary") + "\nversion: " + status.version +
                     "\nuptime: " + format_duration(status.uptime) + "\nconnections: " + std::to_string(status.connections) + "\n";
  if (follower) {
    text += "primary: " + status.primary + (status.primary_connected ? ", connected" : ", not connected") + ", last contact " + contact +
            "\nbehind the primary: " + std::to_string(status.records_behind) + " changes" +
            (status.primary_connected ? "" : " at the last contact") + "\n";
  }
  text += "environments: " + std::to_string(status.environments.size()) + "\n";
  std::vector<std::vector<std::string>> rows;
  for (const EnvironmentInfo& info : status.environments) {
    rows.push_back({"  " + info.name, "revision " + std::to_string(info.revision), std::to_string(info.settings) + " settings",
                    std::to_string(info.bytes) + " bytes"});
  }
  print(text + table(rows));
  return 0;
}

int run_key_add(const Arguments& arguments) {
  const std::string& name = arguments.values.at(0);
  const std::string problem = check_key_name(name);
  if (!problem.empty()) throw Error(Status::usage, problem);
  const auto role_text = arguments.get("role");
  if (!role_text) throw Error(Status::usage, "'key add' needs the option --role admin, reader, agent or follower");
  const auto role = parse_role(*role_text);
  if (!role) throw Error(Status::usage, "unknown role '" + printable(*role_text) + "', expected admin, reader, agent or follower");
  Key key;
  key.name = name;
  key.role = *role;
  key.environments = arguments.all("env");
  for (const std::string& environment : key.environments) {
    const std::string wrong = check_environment_name(environment);
    if (!wrong.empty()) throw Error(Status::usage, wrong);
  }
  std::sort(key.environments.begin(), key.environments.end());
  key.environments.erase(std::unique(key.environments.begin(), key.environments.end()), key.environments.end());
  if (!key.environments.empty() && *role != Role::reader && *role != Role::agent) {
    throw Error(Status::usage, "a key with the role '" + *role_text + "' can not be limited to environments");
  }
  key.secret = random_bytes(kMinSecret);

  Client client(arguments);
  client.connect();
  // The file comes before the request: a key that nobody can read back would be of no use.
  const std::string path = arguments.get("output").value_or(name + ".key");
  const Fd file(::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
  if (!file) throw Error(Status::refused, "cannot create key file '" + path + "': " + error_text(errno));
  try {
    write_all(file.get(), format_key_file({key.name, key.secret}), path);
    if (::fsync(file.get()) != 0) throw StorageError("cannot write '" + path + "': " + error_text(errno));
    client.ask<Done>(MessageKind::add_key, key, MessageKind::done, true);
  } catch (const StorageError& failure) {
    ::unlink(path.c_str());
    throw Error(Status::refused, failure.what());
  } catch (const Error& failure) {
    if (failure.status() == Status::unreachable) {
      throw Error(Status::unreachable, std::string(failure.what()) + "; the key file '" + path + "' stays, 'vitefa key list' shows whether it is valid");
    }
    ::unlink(path.c_str());
    throw;
  }
  print(path + "\n");
  return 0;
}

int run_key_list(const Arguments& arguments) {
  const auto list = Client(arguments).ask<KeyList>(MessageKind::list_keys, NameRequest{}, MessageKind::keys);
  if (arguments.json()) {
    print(json_object({{"keys", json_list(list.keys, [&](const Key& key) {
                          return json_object({{"name", json_quote(key.name)},
                                              {"role", json_quote(role_name(key.role))},
                                              {"environments", json_list(key.environments, [](const std::string& name) { return json_quote(name); })},
                                              {"created", json_quote(format_time(key.created, arguments.local()))}});
                        })}}) +
          "\n");
    return 0;
  }
  std::vector<std::vector<std::string>> rows;
  for (const Key& key : list.keys) {
    std::string environments;
    for (const std::string& name : key.environments) environments += (environments.empty() ? "" : ",") + name;
    rows.push_back({key.name, role_name(key.role), format_time(key.created, arguments.local()), environments.empty() ? "all environments" : environments});
  }
  print(table(rows));
  return 0;
}

int run_key_delete(const Arguments& arguments) {
  const std::string& name = arguments.values.at(0);
  const std::string problem = check_key_name(name);
  if (!problem.empty()) throw Error(Status::usage, problem);
  Client(arguments).ask<Done>(MessageKind::remove_key, NameRequest{"", name, false}, MessageKind::done, true);
  say(arguments, "deleted key " + name);
  return 0;
}

}  // namespace vitefa
