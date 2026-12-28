// A temporary directory in which a test may do everything, and helpers to fill and examine it.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "files/os.hpp"
#include "files/paths.hpp"

namespace test {

class Sandbox {
public:
    // Contains the directories "home" and "work". The file "outside" next to them must never change.
    Sandbox();
    ~Sandbox();  // checks that and removes everything
    Sandbox(const Sandbox&) = delete;
    Sandbox& operator=(const Sandbox&) = delete;

    std::string path(const std::string& name = {}) const;       // in "work"; "/..." starts at the top of the sandbox
    std::string home() const { return top_ + "/home"; }
    std::string trash() const { return home() + "/.local/share/Trash"; }

    // All names are used as in path().
    void file(const std::string& name, const std::string& content = "content\n", mode_t mode = 0644) const;
    void directory(const std::string& name, mode_t mode = 0755) const;
    void link(const std::string& name, const std::string& target) const;
    void pipe(const std::string& name) const;
    void socket(const std::string& name) const;
    void remove(const std::string& name) const;

    std::string read(const std::string& name) const;            // "<missing>" if there is nothing
    bool exists(const std::string& name) const;                 // also a link that leads nowhere
    std::vector<std::string> names(const std::string& name = {}) const;  // sorted

    // One line for each entry below: kind, permissions, content or target, and the time of the last change if wanted.
    std::vector<std::string> tree(const std::string& name = {}, bool with_times = false) const;

    files::Place place(const std::string& name = {}) const;

private:
    std::string top_;
};

// As long as this exists, permissions mean something for the test even if it runs as root. Whatever creates files has to be
// made after it, because the files then belong to another user.
class Unprivileged {
public:
    Unprivileged();
    ~Unprivileged();
    Unprivileged(const Unprivileged&) = delete;
    Unprivileged& operator=(const Unprivileged&) = delete;

    std::string problem;  // why the test cannot run like this; usually empty
};

struct stat status(const std::string& path);
void write_file(const std::string& path, const std::string& content);
std::string read_file(const std::string& path);

}  // namespace test
