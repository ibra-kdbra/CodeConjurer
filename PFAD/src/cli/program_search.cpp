#include "cli/program_search.h"

#include <cerrno>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

namespace calltrace {

namespace {

constexpr int statusNotExecutable = 126;
constexpr int statusNotFound = 127;

// 0, or the reason why the file cannot be executed.
int obstacle(const std::string& path) {
    struct stat info {};
    if (stat(path.c_str(), &info) != 0) return errno;
    if (S_ISDIR(info.st_mode)) return EISDIR;
    // Even root cannot execute a file without any such permission.
    if (!S_ISREG(info.st_mode) || (info.st_mode & 0111) == 0 || access(path.c_str(), X_OK) != 0) return EACCES;
    return 0;
}

int statusFor(int error) { return error == ENOENT || error == ENOTDIR ? statusNotFound : statusNotExecutable; }

}  // namespace

std::string findProgram(const std::string& name, const std::string& searchPath) {
    if (name.find('/') != std::string::npos) {
        if (const int error = obstacle(name)) throw SearchError(name + ": " + strerror(error), statusFor(error));
        return name;
    }
    std::string blocked;
    for (std::size_t start = 0; start <= searchPath.size();) {
        const std::size_t end = std::min(searchPath.find(':', start), searchPath.size());
        std::string directory = searchPath.substr(start, end - start);
        if (directory.empty()) directory = ".";
        const std::string candidate = directory + "/" + name;
        const int error = obstacle(candidate);
        if (error == 0) return candidate;
        if (error == EACCES && blocked.empty()) blocked = candidate;
        start = end + 1;
    }
    if (!blocked.empty()) throw SearchError(blocked + ": " + strerror(EACCES), statusNotExecutable);
    std::string text = name + ": not found in PATH";
    if (obstacle("./" + name) == 0) text += "; to start the program in the current directory, write ./" + name;
    throw SearchError(text, statusNotFound);
}

}  // namespace calltrace
