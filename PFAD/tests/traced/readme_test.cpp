// Runs the commands of the README and compares what they print. The compiler of the README is g++.
#include "support/traced.h"

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace testing_support;

namespace {

struct Command {
    std::string text;
    std::string output;
};

// The blocks that begin with ```console. A line with "$ " is a command, the others are what it prints.
std::vector<Command> commandsOf(const std::string& text) {
    std::vector<Command> all;
    bool inside = false;
    for (const std::string& line : lines(text)) {
        if (line.compare(0, 3, "```") == 0) {
            inside = line == "```console";
        } else if (inside && line.compare(0, 2, "$ ") == 0) {
            all.push_back({line.substr(2), ""});
        } else if (inside) {
            all.back().output += line + "\n";
        }
    }
    return all;
}

// Without what is different in every run: addresses, process numbers.
std::string comparable(const std::string& text) {
    std::string out = withoutAddresses(text);
    for (const std::string mark : {"\"pid\":", "\"tid\":"})
        for (std::size_t at = 0; (at = out.find(mark, at)) != std::string::npos;) {
            at += mark.size();
            out.erase(at, out.find_first_not_of("0123456789", at) - at);
        }
    return out;
}

TEST(Readme, ShowsWhatTheCommandsPrint) {
    REQUIRE_TRACING();
    std::ifstream file(CALLTRACE_TEST_SOURCE "/README.md");
    std::stringstream readme;
    readme << file.rdbuf();
    const auto commands = commandsOf(readme.str());
    ASSERT_GE(commands.size(), 15u);

    Workspace workspace;
    for (const auto& entry : std::filesystem::directory_iterator(CALLTRACE_TEST_SOURCE "/examples"))
        if (entry.path().extension() == ".cpp") std::filesystem::copy(entry.path(), workspace.path());
    RunSettings settings;
    settings.directory = workspace.path();
    settings.environment = {{"PATH", std::filesystem::path(toolPath()).parent_path().string() + ":/usr/local/bin:/usr/bin:/bin"}};
    for (const Command& command : commands) {
        SCOPED_TRACE(command.text);
        const RunResult result = run({"/bin/sh", "-c", command.text}, settings);
        if (command.text.compare(0, 9, "calltrace") == 0) expectClean(result);
        EXPECT_EQ(comparable(result.out + result.err), comparable(command.output));
    }
}

}  // namespace
