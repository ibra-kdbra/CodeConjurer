// readme_check README ROOT PROGRAMS WORK
//
// Checks a README:
//  - in blocks marked as `console`, each command after "$ " is run by the shell, with the folder PROGRAMS in
//    the path and WORK as the current folder, and has to print exactly the lines below it;
//  - a block after a comment <!-- file: ... --> has to be the text of that file, relative to ROOT; a block marked
//    as `cpp` needs such a comment;
//  - every relative link has to lead to a file or folder;
//  - in the README of the project, the table has to contain exactly the patterns that `patterns list` prints.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

int failures = 0;

void fail(std::size_t line, const std::string& what) {
    std::cerr << "line " << line << ": " << what << '\n';
    ++failures;
}

/// Standard output and standard error of a command, mixed as in a terminal.
std::string output_of(const std::string& command) {
    std::string result;
    std::FILE* const pipe = popen(("exec 2>&1\n" + command).c_str(), "r");
    if (pipe == nullptr) return "the shell cannot be started\n";
    char buffer[4096];
    for (std::size_t size = 0; (size = std::fread(buffer, 1, sizeof buffer, pipe)) > 0;) result.append(buffer, size);
    pclose(pipe);
    return result;
}

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return in ? text.str() : "cannot read " + file.string();
}

struct Block {
    std::string kind;
    std::string file;  // from the comment before it
    std::size_t line;
    std::vector<std::string> lines;
};

int run_commands(const Block& block) {
    int commands = 0;
    for (std::size_t i = 0; i < block.lines.size();) {
        const std::size_t line = block.line + i + 1;
        if (block.lines[i].compare(0, 2, "$ ") != 0) {
            fail(line, "output without a command");
            return commands;
        }
        const std::string command = block.lines[i++].substr(2);
        std::string expected;
        for (; i < block.lines.size() && block.lines[i].compare(0, 2, "$ ") != 0; ++i) expected += block.lines[i] + '\n';
        const std::string actual = output_of(command);
        if (actual != expected) fail(line, "\"" + command + "\" prints\n" + actual + "instead of\n" + expected);
        ++commands;
    }
    return commands;
}

void check_links(const std::string& text, std::size_t line, const fs::path& folder) {
    for (std::size_t at = 0; (at = text.find("](", at)) != std::string::npos; ++at) {
        std::string target = text.substr(at + 2, text.find(')', at) - at - 2);
        if (target.find("://") != std::string::npos || target.compare(0, 1, "#") == 0) continue;
        target = target.substr(0, target.find('#'));
        if (!fs::exists(folder / target)) fail(line, "the link to " + target + " leads nowhere");
    }
}

/// The table has a row such as
/// | [Observer](behavioral/observer.hpp) | tells ... | `patterns run observer` |
void check_table(const std::vector<std::string>& readme) {
    std::string rows;
    for (const std::string& line : readme) {
        if (line.find("| `patterns run ") != std::string::npos) rows += line + '\n';
    }
    std::istringstream list(output_of("patterns list"));
    std::string expected;
    for (std::string line; std::getline(list, line);) {
        std::istringstream words(line);
        std::string name;
        std::string category;
        std::string summary;
        words >> name >> category >> std::ws;
        std::getline(words, summary);
        std::string title = output_of("patterns show " + name);
        title = title.substr(0, title.find(" ("));
        std::string file = category + '/' + name + ".hpp";
        for (char& c : file) {
            if (c == '-') c = '_';
        }
        expected += "| [" + title + "](" + file + ") | " + summary + " | `patterns run " + name + "` |\n";
    }
    if (rows != expected) fail(0, "the table of the patterns should be\n" + expected);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) {
        std::cerr << "usage: readme_check README ROOT PROGRAMS WORK\n";
        return 2;
    }
    const fs::path file = argv[1];
    const fs::path root = argv[2];
    const fs::path work = argv[4];
    std::ifstream in(file);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    if (lines.empty()) {
        std::cerr << "cannot read " << file << '\n';
        return 1;
    }

    const char* const path = std::getenv("PATH");
    setenv("PATH", (std::string(argv[3]) + ':' + (path == nullptr ? "" : path)).c_str(), 1);
    fs::remove_all(work);
    fs::create_directories(work);
    fs::current_path(work);

    int commands = 0;
    std::string named_file;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string mark = "<!-- file: ";
        if (lines[i].compare(0, mark.size(), mark) == 0) {
            named_file = lines[i].substr(mark.size(), lines[i].find(" -->") - mark.size());
        } else if (lines[i].compare(0, 3, "```") == 0) {
            Block block{lines[i].substr(3), named_file, i + 1, {}};
            named_file.clear();
            for (++i; i < lines.size() && lines[i] != "```"; ++i) block.lines.push_back(lines[i]);
            if (block.kind == "console") {
                commands += run_commands(block);
            } else if (block.kind == "cpp" || !block.file.empty()) {
                std::string text;
                for (const std::string& line : block.lines) text += line + '\n';
                if (block.file.empty() || read(root / block.file) != text) {
                    fail(block.line, "this is not the text of the file \"" + block.file + "\"");
                }
            }
        } else {
            check_links(lines[i], i + 1, file.parent_path());
        }
    }
    if (fs::equivalent(file.parent_path(), root)) check_table(lines);
    std::cout << commands << " commands, " << failures << " failures\n";
    return failures == 0 && commands > 0 ? 0 : 1;
}
