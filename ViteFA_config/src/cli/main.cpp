#include <csignal>
#include <iostream>
#include <string>
#include <vector>

#include "cli/arguments.h"
#include "cli/client.h"
#include "core/text.h"
#include "version.h"

namespace {

using namespace vitefa;

int run(const std::vector<std::string>& words) {
  const Arguments arguments = parse_arguments(words);
  Output out;
  if (arguments.command != nullptr) {
    if (!arguments.has("help")) return arguments.command->run(arguments);
    out << command_help(*arguments.command);
    out.flush();
    return 0;
  }
  if (arguments.has("version")) {
    out << "vitefa " << kVersion << "\n";
    out.flush();
    return 0;
  }
  if (arguments.values.empty() && !arguments.has("help")) throw Error(Status::usage, "no command is given, see: vitefa help");
  std::string name;
  for (std::size_t i = 1; i < arguments.values.size(); ++i) name += (i > 1 ? " " : "") + arguments.values[i];
  bool found = name.empty();
  if (found) out << general_help();
  for (const Command& command : commands()) {
    // "help env" explains all commands that start with "env".
    if (name != command.name && !(!name.empty() && starts_with(command.name, name + " "))) continue;
    if (found) out << "\n";
    out << command_help(command);
    found = true;
  }
  if (!found) throw Error(Status::usage, "there is no command '" + printable(name) + "', see: vitefa help");
  out.flush();
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  // Closed connections and files that must not grow further are errors of a system call and no reason to be ended.
  std::signal(SIGPIPE, SIG_IGN);
  std::signal(SIGXFSZ, SIG_IGN);
  try {
    return run(std::vector<std::string>(argv + 1, argv + argc));
  } catch (const Error& error) {
    std::cerr << "vitefa: " << error.what() << "\n";
    return static_cast<int>(error.status());
  } catch (const std::bad_alloc&) {
    std::cerr << "vitefa: not enough memory\n";
  } catch (const std::exception& error) {
    std::cerr << "vitefa: " << error.what() << "\n";
  }
  return 1;
}
