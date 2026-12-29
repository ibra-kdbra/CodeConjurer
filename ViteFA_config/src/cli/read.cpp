#include <dirent.h>

#include <algorithm>
#include <cstring>

#include "cli/arguments.h"
#include "cli/client.h"
#include "cli/format.h"
#include "core/json.h"
#include "core/text.h"
#include "vitefa/reader.hpp"

namespace vitefa {
namespace {

constexpr const char* kDirectory = "/dev/shm";
constexpr const char* kPrefix = "vitefa-";

std::string shared_file(const Arguments& arguments) {
  if (arguments.all("env").size() > 1) throw Error(Status::usage, "'read' shows one environment, --env is given twice");
  if (arguments.has("shm") && arguments.has("env")) throw Error(Status::usage, "'read' takes --shm or --env, not both");
  if (const auto file = arguments.get("shm")) return *file;
  if (const auto environment = arguments.get("env")) {
    const std::string problem = check_environment_name(*environment);
    if (!problem.empty()) throw Error(Status::usage, problem);
    return std::string(kDirectory) + "/" + kPrefix + *environment;
  }
  std::vector<std::string> found;
  if (DIR* const entries = ::opendir(kDirectory)) {
    while (const dirent* entry = ::readdir(entries)) {
      const std::string_view name = entry->d_name;
      if (starts_with(name, kPrefix) && check_environment_name(name.substr(std::strlen(kPrefix))).empty()) {
        found.emplace_back(name.substr(std::strlen(kPrefix)));
      }
    }
    ::closedir(entries);
  }
  if (found.empty()) throw Error(Status::missing, std::string("there is no shared memory of an agent in ") + kDirectory + "; use --shm FILE for another place");
  if (found.size() == 1) return std::string(kDirectory) + "/" + kPrefix + found[0];
  std::sort(found.begin(), found.end());
  std::string names;
  for (const std::string& name : found) names += (names.empty() ? "" : ", ") + name;
  throw Error(Status::usage, "this machine has agents for several environments, choose one with --env: " + names);
}

std::string state_text(const vitefa_state& state, bool json, bool local) {
  const std::string contact = state.last_contact == 0 ? "never" : format_time(state.last_contact, local);
  if (json) {
    return json_object({{"environment", json_quote(state.environment)},
                        {"exists", json_bool(state.exists != 0)},
                        {"revision", std::to_string(state.revision)},
                        {"settings", std::to_string(state.settings)},
                        {"connected", json_bool(state.connected != 0)},
                        {"last_contact", state.last_contact == 0 ? "null" : json_quote(contact)},
                        {"contact_age_ms", state.contact_age < 0 ? "null" : std::to_string(state.contact_age)}}) +
           "\n";
  }
  return "environment: " + std::string(state.environment) + (state.exists != 0 ? "" : " (environment deleted or not created yet)") +
         "\nrevision: " + std::to_string(state.revision) + "\nsettings: " + std::to_string(state.settings) +
         "\nconnected: " + (state.connected != 0 ? "yes" : "no") + "\nlast contact: " + contact +
         (state.contact_age < 0 ? "" : " (" + format_duration(state.contact_age) + " ago)") + "\n";
}

std::string json_read(std::string_view name, const vitefa_value& value) {
  return json_object({{"name", json_quote(name)},
                      {"type", json_quote(type_name(static_cast<ValueType>(value.type)))},
                      {"value", json_quote(std::string_view(value.text, value.length))},
                      {"revision", std::to_string(value.revision)}});
}

}  // namespace

int run_read(const Arguments& arguments) {
  const int kinds = static_cast<int>(arguments.values.size()) + static_cast<int>(arguments.has("all")) + static_cast<int>(arguments.has("state"));
  if (kinds != 1) throw Error(Status::usage, "'read' needs one of: NAME, --all, --state");
  if (arguments.has("raw") && (arguments.values.empty() || arguments.json())) throw Error(Status::usage, "--raw is only for one setting and not for JSON");
  Output out;
  try {
    const Reader reader = Reader::from_file(shared_file(arguments));
    if (arguments.has("state")) {
      out << state_text(reader.state(), arguments.json(), arguments.local());
    } else if (arguments.has("all")) {
      const ReadSnapshot snapshot = reader.snapshot();
      if (arguments.json()) out << "{\"revision\": " << std::to_string(snapshot.revision()) << ", \"settings\": [";
      bool first = true;
      snapshot.for_each([&](std::string_view name, const vitefa_value& value) {
        if (arguments.json()) {
          out << (first ? "" : ", ") << json_read(name, value);
        } else {
          out << name << " = " << printable(std::string_view(value.text, value.length)) << "\n";
        }
        first = false;
      });
      if (arguments.json()) out << "]}\n";
    } else {
      const std::string& name = arguments.values[0];
      const std::string problem = check_setting_name(name);
      if (!problem.empty()) throw Error(Status::usage, problem);
      const auto value = reader.find(name);
      if (!value) {
        const vitefa_state state = reader.state();
        throw Error(Status::missing, "setting '" + name + "' does not exist in environment '" + state.environment + "'");
      }
      if (arguments.json()) {
        out << json_read(name, {value->text.c_str(), value->text.size(), value->type, value->revision}) << "\n";
      } else if (arguments.has("raw")) {
        out << value->text;
      } else {
        out << (Output::is_terminal() ? printable(value->text) : value->text) << "\n";
      }
    }
  } catch (const ReadError& problem) {
    throw Error(Status::refused, problem.what());
  }
  out.flush();
  return 0;
}

}  // namespace vitefa
