#include "core/model.h"

#include <algorithm>

#include "core/json.h"
#include "core/text.h"

namespace vitefa {

const char* type_name(ValueType type) {
  switch (type) {
    case ValueType::json: return "json";
    case ValueType::list: return "list";
    case ValueType::map: return "map";
    case ValueType::string: break;
  }
  return "string";
}

std::optional<ValueType> parse_type(std::string_view name) {
  for (const ValueType type : {ValueType::string, ValueType::json, ValueType::list, ValueType::map}) {
    if (name == type_name(type)) return type;
  }
  return std::nullopt;
}

const char* role_name(Role role) {
  switch (role) {
    case Role::admin: return "admin";
    case Role::agent: return "agent";
    case Role::follower: return "follower";
    case Role::reader: break;
  }
  return "reader";
}

std::optional<Role> parse_role(std::string_view name) {
  for (const Role role : {Role::admin, Role::reader, Role::agent, Role::follower}) {
    if (name == role_name(role)) return role;
  }
  return std::nullopt;
}

void require_value(std::string_view setting, ValueType type, std::string_view value) {
  const std::string start = "value of '" + printable(setting) + "' ";
  const std::string problem = check_value_text(value);
  if (!problem.empty()) throw Error(Status::usage, start + problem);
  if (type == ValueType::string) return;
  const JsonOuter outer = type == ValueType::list ? JsonOuter::array : type == ValueType::map ? JsonOuter::object : JsonOuter::any;
  const JsonError error = check_json(value, outer);
  if (error.empty()) return;
  const char* wanted = type == ValueType::list ? "a list" : type == ValueType::map ? "a map" : "JSON";
  throw Error(Status::usage, start + "is not " + wanted + ": " + error.message());
}

SettingPtr find_setting(const SettingSet& settings, std::string_view name) {
  const auto found = settings.find(name);
  return found == settings.end() ? nullptr : *found;
}

void put_setting(SettingSet& settings, SettingPtr setting) {
  auto place = settings.lower_bound(std::string_view(setting->name));
  if (place != settings.end() && (*place)->name == setting->name) place = settings.erase(place);
  settings.insert(place, std::move(setting));
}

void erase_setting(SettingSet& settings, std::string_view name) {
  const auto found = settings.find(name);
  if (found != settings.end()) settings.erase(found);
}

bool Key::allows(std::string_view environment) const {
  return environments.empty() || std::find(environments.begin(), environments.end(), environment) != environments.end();
}

}  // namespace vitefa
