// What is known about one entry of a directory.
#pragma once

#include <sys/stat.h>
#include <time.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "files/os.hpp"

namespace files {

enum class Kind { file, directory, link, pipe, socket, device, unknown };

Kind kind_of(mode_t mode);

struct Entry {
    std::string name;  // the bytes of the file system
    Kind kind = Kind::unknown;
    int error = 0;  // why the entry could not be examined
    mode_t mode = 0;
    std::uint64_t size = 0;
    timespec changed{};
    uid_t user = 0;
    gid_t group = 0;
    dev_t device = 0;
    ino_t number = 0;
    // For links only.
    std::string target;
    std::optional<Kind> target_kind;  // nothing if the link cannot be followed
    int target_error = 0;             // why it cannot be followed
    bool target_executable = false;

    bool is_hidden() const { return !name.empty() && name[0] == '.'; }
    bool leads_to_directory() const {
        return kind == Kind::directory || (kind == Kind::link && target_kind == Kind::directory);
    }
    bool is_executable() const { return kind == Kind::file && (mode & 0111) != 0; }
    bool is_broken_link() const { return kind == Kind::link && !target_kind; }
};

// Never fails: an entry that cannot be examined carries the reason.
Entry examine(Os& os, int directory, const std::string& name);

// The sign behind the name: / directory, @ link, @! link that cannot be followed, * executable, | pipe, = socket, # device,
// ? not examinable.
std::string sign_of(const Entry& entry);

// Why a link cannot be followed: "missing", or the reason of the system if its target may well exist.
std::string target_problem(const Entry& entry);
// drwxr-xr-x as in "ls -l"
std::string permissions_text(const Entry& entry);
// 1.5K, 310M; powers of 1024
std::string size_text(std::uint64_t bytes);
// 2024-05-17 14:03 in local time
std::string time_text(const timespec& time);

}  // namespace files
