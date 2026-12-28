#include "start.hpp"

#include <limits.h>
#include <stdlib.h>
#include <unistd.h>

#include <cerrno>
#include <memory>
#include <utility>

namespace app {
namespace {

using files::Failure;

bool same_directory(files::Os& os, const std::string& a, const std::string& b) {
    struct stat first {};
    struct stat second {};
    return os.stat_at(AT_FDCWD, a, first, true) == 0 && os.stat_at(AT_FDCWD, b, second, true) == 0 &&
           first.st_dev == second.st_dev && first.st_ino == second.st_ino;
}

std::string current_directory(files::Os& os, const std::string& shell_directory) {
    if (!shell_directory.empty() && shell_directory[0] == '/' && same_directory(os, shell_directory, ".")) {
        return files::normalized(shell_directory);
    }
    const std::unique_ptr<char, decltype(&free)> path(getcwd(nullptr, 0), &free);
    if (!path) throw Failure{"the current directory", errno, {}};
    return path.get();
}

files::Place open_place(files::Os& os, const std::string& directory, const std::string& shell_directory) {
    std::string path = directory;
    if (path.empty() || path[0] != '/') path = files::join(current_directory(os, shell_directory), directory);
    path = files::normalized(path);
    // Behind a link ".." is not the directory that stands before it in the path. The system decides.
    if (!directory.empty() && !same_directory(os, path, directory)) {
        const std::unique_ptr<char, decltype(&free)> real(realpath(directory.c_str(), nullptr), &free);
        if (real) path = real.get();
        else if (errno != ENAMETOOLONG) throw Failure{directory, errno, {}};
    }
    // Opened as it was given: the way from the root to the current directory may be closed for this user.
    try {
        files::Handle handle = files::open_directory(os, directory.empty() ? "." : directory);
        files::require_entering(os, handle.get(), path);
        return {path, std::make_shared<files::Handle>(std::move(handle))};
    } catch (const Failure& failure) {
        throw Failure{directory.empty() ? path : directory, failure.error, {}};
    }
}

}  // namespace

Start find_start(files::Os& os, const std::string& argument, const std::string& shell_directory) {
    if (argument.empty()) return {open_place(os, {}, shell_directory), {}};
    struct stat info {};
    const bool found = os.stat_at(AT_FDCWD, argument, info, true) == 0;
    // A path that is too long for one call can still be opened step by step.
    if (found ? S_ISDIR(info.st_mode) : errno == ENAMETOOLONG) return {open_place(os, argument, shell_directory), {}};
    if (os.stat_at(AT_FDCWD, argument, info, false) != 0) throw Failure{argument, errno, {}};
    const std::size_t slash = argument.rfind('/');
    const std::string directory = slash == std::string::npos ? "." : slash == 0 ? "/" : argument.substr(0, slash);
    return {open_place(os, directory, shell_directory), argument.substr(slash + 1)};
}

}  // namespace app
