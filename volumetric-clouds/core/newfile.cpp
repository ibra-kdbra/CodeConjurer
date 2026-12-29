#include "newfile.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <memory>
#include <system_error>

namespace nimbus {
namespace {

[[noreturn]] void fail(int error = errno) { throw std::system_error(error, std::generic_category()); }

}  // namespace

NewFile::NewFile(const std::string& path) : target_(path) {
    struct stat info {};
    const bool exists = ::stat(path.c_str(), &info) == 0;
    int file = -1;
    if (exists && !S_ISREG(info.st_mode)) {
        file = ::open(path.c_str(), O_WRONLY | O_CLOEXEC);
        if (file < 0) fail();
    } else {
        if (exists) {
            // A file that may not be changed is not replaced either, and a link stays a link.
            if (::access(path.c_str(), W_OK) != 0) fail();
            const std::unique_ptr<char, decltype(&std::free)> real(::realpath(path.c_str(), nullptr), &std::free);
            if (!real) fail();
            target_ = real.get();
        }
        for (int i = 0; i < 100 && file < 0; ++i) {
            fresh_ = target_ + ".new" + std::to_string(::getpid()) + "-" + std::to_string(i);
            file = ::open(fresh_.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
            if (file < 0 && errno != EEXIST) break;
        }
        if (file < 0) {
            fresh_.clear();
            fail();
        }
        // Not every file system knows permissions.
        if (exists && ::fchmod(file, info.st_mode & 07777) != 0 && errno != EPERM && errno != ENOTSUP) {
            const int error = errno;
            ::close(file);
            drop();
            fail(error);
        }
    }
    file_ = ::fdopen(file, "wb");
    if (!file_) {
        const int error = errno;
        ::close(file);
        drop();
        fail(error);
    }
}

NewFile::~NewFile() { drop(); }

void NewFile::drop() {
    if (file_) std::fclose(file_);
    file_ = nullptr;
    if (!fresh_.empty()) ::unlink(fresh_.c_str());
    fresh_.clear();
}

void NewFile::write(const void* data, std::size_t size) {
    if (std::fwrite(data, 1, size, file_) != size) fail();
}

void NewFile::commit() {
    int error = std::fflush(file_) == 0 ? 0 : errno;
    if (error == 0 && !fresh_.empty() && ::fsync(::fileno(file_)) != 0 && errno != EINVAL) error = errno;
    if (std::fclose(file_) != 0 && error == 0) error = errno;
    file_ = nullptr;
    if (error == 0 && !fresh_.empty() && std::rename(fresh_.c_str(), target_.c_str()) != 0) error = errno;
    if (error == 0) fresh_.clear();
    drop();
    if (error != 0) fail(error);
}

}  // namespace nimbus
