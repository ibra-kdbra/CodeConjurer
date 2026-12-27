// Runs the shell examples of the README. In the blocks marked ```console, a line that begins with
// "$ " is a command, lines that begin with "> " continue it, and the others are what it prints.
// All blocks run one after the other in the same directory.

#include "process.hpp"
#include "support.hpp"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace {

struct Command {
    std::string text;
    std::string output;
};

std::vector<Command> commands_of(const std::string& readme) {
    std::vector<Command> commands;
    std::istringstream lines(readme);
    bool inside = false;
    bool continues = false;
    for (std::string line; std::getline(lines, line);) {
        if (line.rfind("```", 0) == 0) {
            inside = line == "```console";
        } else if (inside && line.rfind("$ ", 0) == 0) {
            commands.push_back({line.substr(2), ""});
            continues = true;
        } else if (inside && continues && line.rfind("> ", 0) == 0) {
            commands.back().text += "\n" + line.substr(2);
        } else if (inside) {
            continues = false;
            commands.back().output += line + "\n";
        }
    }
    return commands;
}

}  // namespace

TEST(Readme, ShellExamples) {
    const std::vector<Command> commands = commands_of(test::content_of(README));
    ASSERT_GE(commands.size(), 10U);
    const test::Directory directory;
    const std::string tool_directory = std::filesystem::path(JSONCONV).parent_path().string();
    ASSERT_EQ(::setenv("PATH", (tool_directory + ":" + std::getenv("PATH")).c_str(), 1), 0);
    for (const Command& command : commands) {
        test::Result result = test::run({{"sh", "-c", command.text}, "", directory.path(), {}, true});
        // The README, like a terminal, does not show the CR in front of the line feeds of CSV.
        result.output.erase(std::remove(result.output.begin(), result.output.end(), '\r'), result.output.end());
        EXPECT_EQ(result.output, command.output) << "$ " << command.text;
    }
}
