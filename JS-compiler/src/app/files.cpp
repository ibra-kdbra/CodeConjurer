#include "app/files.h"

#include "base/fault.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace jsteps {

namespace {

// Closes a descriptor at the end of a block.
class Descriptor {
public:
    explicit Descriptor(int number) : number_(number) {}
    ~Descriptor() {
        if (number_ > 2) {
            ::close(number_);
        }
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;

    int number() const { return number_; }
    // Whether everything that was written has arrived. Some file systems report a
    // failure only here.
    bool close() { return ::close(std::exchange(number_, -1)) == 0; }

private:
    int number_;
};

[[noreturn]] void fail(const char* action, const std::string& path) {
    const int reason = errno;
    throw FileError(std::string("cannot ") + action + " " + shownName(path) + ": " + std::strerror(reason));
}

}  // namespace

std::string shownName(const std::string& path) { return path == "-" ? "<stdin>" : path; }

std::string readFile(const std::string& path, std::size_t limit) {
    const Descriptor file(path == "-" ? STDIN_FILENO : ::open(path.c_str(), O_RDONLY | O_CLOEXEC));
    if (file.number() < 0) {
        fail("read", path);
    }
    std::string content;
    std::string block(64 * 1024, '\0');
    for (;;) {
        const ssize_t count = ::read(file.number(), block.data(), block.size());
        if (count < 0 && canRepeat(file.number(), false)) {
            continue;
        }
        if (count < 0) {
            fail("read", path);
        }
        if (count == 0) {
            return content;
        }
        content.append(block, 0, static_cast<std::size_t>(count));
        if (content.size() > limit) {
            throw LimitReached(shownName(path) + " is larger than the memory limit");
        }
    }
}

void writeFile(const std::string& path, const std::function<void(Output&)>& print) {
    if (path == "-") {
        FileOutput output(STDOUT_FILENO, "standard output", false);
        print(output);
        output.flush();
        return;
    }
    Descriptor file(::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666));
    if (file.number() < 0) {
        fail("write to", path);
    }
    FileOutput output(file.number(), path, false);
    print(output);
    output.flush();
    if (!file.close()) {
        fail("write to", path);
    }
}

bool isSameFile(const std::string& one, const std::string& other) {
    struct stat first {};
    struct stat second {};
    return one != "-" && other != "-" && ::stat(one.c_str(), &first) == 0 && ::stat(other.c_str(), &second) == 0 &&
           S_ISREG(first.st_mode) && first.st_dev == second.st_dev && first.st_ino == second.st_ino;
}

void writeFile(const std::string& path, std::string_view content) {
    writeFile(path, [&](Output& output) { output.write(content); });
}

}  // namespace jsteps
