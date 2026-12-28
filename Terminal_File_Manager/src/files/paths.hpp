// Paths as text, and directories opened by path.
#pragma once

#include <memory>
#include <string>

#include "files/os.hpp"

namespace files {

// A directory that is open. It can be used even if its path is too long for the system.
struct Place {
    std::string path;  // as the user has reached it, so links may be part of it
    std::shared_ptr<const Handle> handle;
};

// "/a/b" and "c" to "/a/b/c".
std::string join(const std::string& directory, const std::string& name);
std::string parent_of(const std::string& path);  // "/" for "/"
std::string name_of(const std::string& path);    // empty for "/"
// Removes "." and "..", double and trailing slashes from an absolute path, without looking at the disk.
std::string normalized(const std::string& path);
// "~/x" for a path below the home directory.
std::string with_tilde(const std::string& path, const std::string& home);
// The opposite, for text typed by the user. Only "~" alone or before a slash is special.
std::string without_tilde(const std::string& path, const std::string& home);

// Opens a directory. The path may be longer than the system accepts in one call. If the directory may be entered but not
// read, the handle still serves as a starting point for other calls. Throws Failure.
Handle open_directory(Os& os, const std::string& path);
Handle open_below(Os& os, int directory, const std::string& name);  // the same for an entry of an open directory
// Throws Failure if the open directory may be read but not entered. Only the names in it are known then, nothing in it can
// be used, and no shell can change to it.
void require_entering(Os& os, int directory, const std::string& path);

// True if the directory `inner` is the one with this device and number, or lies somewhere below it.
bool is_inside(Os& os, int inner, dev_t device, ino_t number);

}  // namespace files
