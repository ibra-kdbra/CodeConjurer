#include "cli/format.h"

#include <set>

#include "core/json.h"
#include "core/text.h"

namespace vitefa {
namespace {

constexpr const char* kExportFormat = "vitefa-export-1";

std::string json_value(const std::optional<NewValue>& value) {
  if (!value) return "null";
  return json_object({{"type", json_quote(type_name(value->type))}, {"value", json_quote(value->value)}});
}

}  // namespace

std::string json_object(std::initializer_list<std::pair<const char*, std::string>> members) {
  std::string text = "{";
  for (const auto& member : members) text += (text.size() > 1 ? ", " : "") + json_quote(member.first) + ": " + member.second;
  return text + "}";
}

std::string json_setting(const Setting& setting, bool local) {
  return json_object({{"name", json_quote(setting.name)},
                      {"type", json_quote(type_name(setting.type))},
                      {"value", json_quote(setting.value)},
                      {"revision", std::to_string(setting.revision)},
                      {"created", json_quote(format_time(setting.created, local))},
                      {"changed", json_quote(format_time(setting.changed, local))},
                      {"administrator", json_quote(setting.admin)}});
}

std::string json_change(const ChangeLine& change) {
  return json_object({{"name", json_quote(change.name)}, {"before", json_value(change.before)}, {"after", json_value(change.after)}});
}

std::string json_commit(const CommitLine& commit, bool local) {
  return json_object({{"revision", std::to_string(commit.revision)},
                      {"time", json_quote(format_time(commit.time, local))},
                      {"administrator", json_quote(commit.admin)},
                      {"comment", json_quote(commit.comment)},
                      {"settings", json_list(commit.changes, json_change)}});
}

std::string json_environment(const EnvironmentInfo& info, bool local) {
  return json_object({{"name", json_quote(info.name)},
                      {"revision", std::to_string(info.revision)},
                      {"oldest_revision", std::to_string(info.oldest_revision)},
                      {"settings", std::to_string(info.settings)},
                      {"bytes", std::to_string(info.bytes)},
                      {"created", json_quote(format_time(info.created, local))},
                      {"changed", json_quote(format_time(info.changed, local))}});
}

std::string text_difference(const ChangeLine& change) {
  if (!change.after) return "- " + change.name + " = " + printable(change.before->value);
  const std::string line = change.name + " = " + printable(change.after->value);
  if (!change.before) return "+ " + line;
  std::string old = "(was " + printable(change.before->value);
  if (change.before->type != change.after->type) {
    old += std::string(", type ") + type_name(change.before->type) + " and not " + type_name(change.after->type);
  }
  return "~ " + line + " " + old + ")";
}

std::string text_commit(const CommitLine& commit, bool local) {
  std::string text;
  for (const ChangeLine& change : commit.changes) {
    text += std::to_string(commit.revision) + " " + format_time(commit.time, local) + " " + commit.admin + " " + text_difference(change);
    if (!commit.comment.empty()) text += " # " + commit.comment;
    text += "\n";
  }
  return text;
}

std::string export_document(const std::string& environment, const std::vector<Setting>& settings) {
  std::string text = "{\n  \"format\": " + json_quote(kExportFormat) + ",\n  \"environment\": " + json_quote(environment) + ",\n  \"settings\": [";
  bool first = true;
  for (const Setting& setting : settings) {
    text += first ? "\n" : ",\n";
    first = false;
    text += "    " + json_object({{"name", json_quote(setting.name)}, {"type", json_quote(type_name(setting.type))}, {"value", json_quote(setting.value)}});
  }
  return text + (first ? "]\n}\n" : "\n  ]\n}\n");
}

std::vector<Edit> read_document(const std::string& text, const std::string& file) {
  const auto refuse = [&](const std::string& problem) { throw Error(Status::usage, file + ": " + problem); };
  JsonValue document;
  const JsonError error = parse_json(text, document);
  if (!error.empty()) refuse(error.message());
  const JsonValue* format = document.find("format");
  if (format == nullptr || format->kind != JsonValue::Kind::string || format->text != kExportFormat) {
    refuse(std::string("this is not a file of 'vitefa export': \"format\" must be \"") + kExportFormat + "\"");
  }
  for (const auto& member : document.members) {
    if (member.first != "format" && member.first != "environment" && member.first != "settings") {
      refuse("unknown name '" + printable(member.first) + "'");
    }
  }
  const JsonValue* settings = document.find("settings");
  if (settings == nullptr || settings->kind != JsonValue::Kind::array) refuse("\"settings\" must be a list");
  std::vector<Edit> edits;
  std::set<std::string> names;
  for (std::size_t i = 0; i < settings->items.size(); ++i) {
    const JsonValue& item = settings->items[i];
    const std::string place = "setting " + std::to_string(i + 1) + " of the list";
    Edit edit;
    std::string type = "string";
    bool named = false;
    bool valued = false;
    for (const auto& member : item.members) {
      if (member.second.kind != JsonValue::Kind::string) refuse(place + ": '" + printable(member.first) + "' must be a text in quotes");
      if (member.first == "name") {
        edit.name = member.second.text;
        named = true;
      } else if (member.first == "type") {
        type = member.second.text;
      } else if (member.first == "value") {
        edit.value = member.second.text;
        valued = true;
      } else {
        refuse(place + ": unknown name '" + printable(member.first) + "'");
      }
    }
    if (!named || !valued) refuse(place + " needs \"name\" and \"value\"");
    if (const std::string problem = check_setting_name(edit.name); !problem.empty()) refuse(place + ": " + problem);
    if (!names.insert(edit.name).second) refuse("setting '" + edit.name + "' appears twice");
    const auto known = parse_type(type);
    if (!known) refuse(place + ": unknown type '" + printable(type) + "'");
    edit.type = *known;
    try {
      require_value(edit.name, edit.type, edit.value);
    } catch (const Error& problem) {
      refuse(problem.what());
    }
    edits.push_back(std::move(edit));
  }
  return edits;
}

}  // namespace vitefa
