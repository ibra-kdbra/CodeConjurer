// README.md and the manual pages say what the program does: every command in README.md is executed, and nothing is
// missing in the lists.
#include <map>
#include <set>

#include "core/config.h"
#include "process_support.h"

namespace vitefa::test {
namespace {

const std::string kSource = VITEFA_SOURCE_DIR;

struct Step {
  std::string command;
  std::string expected;
};

// The blocks marked with "console": lines with "$ " are commands, the others their output.
std::vector<Step> console_steps(const std::string& readme) {
  std::vector<Step> steps;
  std::istringstream lines(readme);
  std::string line;
  bool inside = false;
  while (std::getline(lines, line)) {
    if (line.rfind("```", 0) == 0) {
      inside = line == "```console";
    } else if (inside && line.rfind("$ ", 0) == 0) {
      steps.push_back({line.substr(2), ""});
    } else if (inside && !steps.empty()) {
      steps.back().expected += line + "\n";
    }
  }
  return steps;
}

std::string replace_all(std::string text, const std::string& from, const std::string& to) {
  for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) text.replace(at, from.size(), to);
  return text;
}

// The environment "shop" gets a name of its own, because its shared memory has a fixed place on the machine. Names of
// files that contain the word stay.
std::string rename_environment(const std::string& text, const std::string& name) {
  const auto part_of_a_name = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '_'; };
  std::string result;
  for (std::size_t i = 0; i < text.size();) {
    const bool starts = i == 0 || (!part_of_a_name(text[i - 1]) && text[i - 1] != '/');
    const bool ends = i + 4 >= text.size() || !part_of_a_name(text[i + 4]);
    if (text.compare(i, 4, "shop") == 0 && starts && ends) {
      result += name;
      i += 4;
    } else {
      result += text[i++];
    }
  }
  return result;
}

std::string free_port() {
  static std::vector<int> open;  // held until the end, so that no port is found twice
  const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  const int one = 1;
  ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t length = sizeof address;
  EXPECT_EQ(::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address), 0);
  EXPECT_EQ(::getsockname(fd, reinterpret_cast<sockaddr*>(&address), &length), 0);
  open.push_back(fd);
  return std::to_string(ntohs(address.sin_port));
}

TEST(Readme, EveryCommandWorksAsShown) {
  const std::string name = "shop-" + std::to_string(::getpid());
  std::string readme = read_text(kSource + "/README.md");
  // Other ports, because the ones of README.md may be in use. The first one is the default of the commands, which is
  // replaced with a variable.
  const std::string first_port = free_port();
  readme = replace_all(readme, "20000", first_port);
  readme = replace_all(readme, "20001", free_port());
  readme = replace_all(readme, "20002", free_port());
  std::vector<Step> steps = console_steps(readme);
  ASSERT_GT(steps.size(), 30U);

  const TemporaryDirectory directory;
  std::filesystem::create_directory(directory / "bin");
  std::filesystem::create_symlink(VITEFA_PROGRAM, directory / "bin/vitefa");
  std::string script = "trap 'kill $(jobs -p) 2> /dev/null; wait' EXIT\n";
  for (std::size_t i = 0; i < steps.size(); ++i) {
    Step& step = steps[i];
    step.command = rename_environment(step.command, name);
    step.expected = rename_environment(step.expected, name);
    script += "echo '@@" + std::to_string(i) + "'\n" + step.command + "\n";
    if (step.command.back() == '&') {
      // Somebody who types waits for this line, too.
      const std::string line = step.expected.substr(0, step.expected.find('\n'));
      script += "for i in $(seq 1000); do sed '1,/^@@" + std::to_string(i) + "$/d' \"$OUTPUT\" | grep -qF '" + line + "' && break; sleep 0.02; done\n";
    }
    // The compiled example and the script are used from the directory of the demonstration.
    if (i == 0) script += "ln -s '" VITEFA_EXAMPLE "' shop; cp '" + kSource + "/examples/shop.sh' .\n";
  }
  write_text(directory / "script", script);
  const int output = ::open((directory / "output").c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
  {
    // Standard error of the commands is part of what README.md shows.
    Process shell({"/bin/bash", "-c", "exec 2>&1; source ./script"}, directory.path(),
                  {"PATH=" + (directory / "bin") + ":/usr/bin:/bin", "OUTPUT=" + (directory / "output"), "VITEFA_SERVER=127.0.0.1:" + first_port}, -1, output);
    if (!eventually([&] { return !shell.running(); }, 60000)) {
      shell.send(SIGTERM);  // runs the trap, which ends the services
      ADD_FAILURE() << "the commands take too long";
      shell.wait();
    }
  }
  ::close(output);
  std::filesystem::remove("/dev/shm/vitefa-" + name);

  std::string found = read_text(directory / "output");
  for (std::size_t i = 0; i < steps.size(); ++i) {
    const std::string marker = "@@" + std::to_string(i) + "\n";
    const std::size_t begin = found.find(marker);
    ASSERT_NE(begin, std::string::npos) << "the shell ended before: " << steps[i].command;
    const std::size_t end = found.find("@@" + std::to_string(i + 1) + "\n", begin);
    const std::size_t start = begin + marker.size();
    EXPECT_EQ(found.substr(start, end == std::string::npos ? end : end - start), steps[i].expected) << "$ " << steps[i].command;
  }
}

TEST(Readme, ExamplesAreTheFiles) {
  const std::string readme = read_text(kSource + "/README.md");
  for (const char* file : {"/examples/shop.cpp", "/examples/shop.sh"}) {
    const std::string text = read_text(kSource + file);
    ASSERT_FALSE(text.empty());
    EXPECT_NE(readme.find("\n" + text + "```\n"), std::string::npos) << file;
  }
}

TEST(Documentation, NothingIsMissing) {
  Site site;
  const std::string readme = read_text(kSource + "/README.md");
  const std::string page = replace_all(read_text(kSource + "/man/vitefa.1"), "\\-", "-");
  std::istringstream lines(site.ok({"help"}));
  std::string line;
  int commands = 0;
  while (std::getline(lines, line)) {
    if (line.rfind("  ", 0) != 0 || line[2] == ' ') continue;
    ++commands;
    const std::string usage = line.substr(2, line.find("  ", 2) - 2);  // "env add ENV"
    EXPECT_NE(readme.find("| `" + usage + "` |"), std::string::npos) << usage;
    std::istringstream words(usage);
    std::string word;
    Words name = {"help"};
    std::string joined;
    while (words >> word && std::islower(static_cast<unsigned char>(word[0])) != 0) {
      name.push_back(word);
      joined += (joined.empty() ? "" : " ") + word;
    }
    EXPECT_NE(page.find(joined), std::string::npos) << joined;
    // Each option of this command is in the row of README.md, or in the text about the common ones.
    const std::size_t row = readme.find("| `" + usage + "` |");
    const std::string row_text = readme.substr(row, readme.find('\n', row) - row);
    std::istringstream help(site.ok(name));
    while (std::getline(help, word)) {
      if (word.rfind("  --", 0) != 0) continue;
      const std::string option = word.substr(2, word.find(' ', 2) - 2);
      static const std::set<std::string> common = {"--server", "--key", "--config", "--json", "--local", "--verbose", "--help"};
      EXPECT_NE(common.count(option) != 0 ? readme.find(option) : row_text.find("`" + option), std::string::npos) << joined << " " << option;
      EXPECT_NE(page.find(option), std::string::npos) << option;
    }
  }
  EXPECT_EQ(commands, 25);

  const std::string conf = replace_all(read_text(kSource + "/man/vitefa.conf.5"), "\\-", "-");
  for (const ConfigField& field : config_fields()) {
    EXPECT_NE(readme.find("`" + std::string(field.name) + "`"), std::string::npos) << field.name;
    EXPECT_NE(conf.find(field.name), std::string::npos) << field.name;
    if (field.fallback == nullptr) continue;
    EXPECT_NE(readme.find("`" + std::string(field.fallback) + "`"), std::string::npos) << field.name << " " << field.fallback;
    EXPECT_NE(conf.find("(" + std::string(field.fallback) + ")"), std::string::npos) << field.name << " " << field.fallback;
  }
}

}  // namespace
}  // namespace vitefa::test
