#include "files.h"

#include "failure.h"
#include "player.h"

#include <cerrno>
#include <cstring>
#include <memory>

#if defined(__unix__) || defined(__APPLE__)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ai2048 {

namespace fs = std::filesystem;

std::string read_text(const fs::path& path, std::size_t most_bytes)
{
    const auto fail = [&](const std::string& reason) {
        throw FileFailure("cannot read " + path.u8string() + ": " + reason);
    };
    std::error_code error;
    if (fs::is_directory(path, error))
        fail("it is a directory");
    const std::unique_ptr<std::FILE, int (*)(std::FILE*)> file(std::fopen(path.string().c_str(), "rb"), std::fclose);
    if (!file)
        fail(std::strerror(errno));
    std::string text;
    char bytes[65536];
    while (const std::size_t count = std::fread(bytes, 1, sizeof bytes, file.get())) {
        if (text.size() + count > most_bytes)
            fail("it is larger than " + std::to_string(most_bytes) + " bytes");
        text.append(bytes, count);
    }
    if (std::ferror(file.get()))
        fail(std::strerror(errno));
    return text;
}

NewFile::NewFile(const fs::path& path) : shown_(path), target_(path)
{
    std::error_code error;
    const fs::file_status status = fs::status(path, error);
    if (fs::is_directory(status))
        throw FileFailure("cannot write " + path.u8string() + ": it is a directory");
    if (fs::exists(status) && !fs::is_regular_file(status)) {
        file_ = std::fopen(path.string().c_str(), "wb");
        if (file_ == nullptr)
            fail(errno);
        return;
    }
    // The link stays a link, its target gets the new content.
    if (fs::is_symlink(fs::symlink_status(path, error))) {
        target_ = fs::weakly_canonical(path, error);
        if (error)
            throw FileFailure("cannot write " + path.u8string() + ": " + error.message());
    }
    // "x" never opens a file that is already there.
    for (int attempt = 0; attempt < 100 && file_ == nullptr; ++attempt) {
        temporary_ = target_;
        temporary_ += "." + std::to_string(accidental_seed()) + ".new";
        file_ = std::fopen(temporary_.string().c_str(), "wbx");
        if (file_ == nullptr && errno != EEXIST) {
            const int reason = errno;
            temporary_.clear();
            fail(reason);
        }
    }
    if (file_ == nullptr)
        fail(EEXIST);
#if defined(__unix__) || defined(__APPLE__)
    // The new file has the rights of the one it replaces. If that is not allowed, it keeps the ones of a new file.
    struct stat before;
    if (::stat(target_.c_str(), &before) == 0 && ::fchmod(::fileno(file_), before.st_mode & 0777) != 0)
        errno = 0;
#endif
}

NewFile::~NewFile()
{
    if (file_ != nullptr)
        std::fclose(file_);
    std::error_code ignored;
    if (!temporary_.empty())
        fs::remove(temporary_, ignored);
}

void NewFile::fail(int error)
{
    throw FileFailure("cannot write " + shown_.u8string() + ": " + std::strerror(error));
}

void NewFile::write(const void* bytes, std::size_t count)
{
    if (std::fwrite(bytes, 1, count, file_) != count)
        fail(errno);
}

void NewFile::commit()
{
    if (std::fflush(file_) != 0)
        fail(errno);
#if defined(__unix__) || defined(__APPLE__)
    if (!temporary_.empty() && ::fsync(::fileno(file_)) != 0)
        fail(errno);
#endif
    std::FILE* const file = file_;
    file_ = nullptr;
    if (std::fclose(file) != 0)
        fail(errno);
    if (temporary_.empty())
        return;
    std::error_code error;
    fs::rename(temporary_, target_, error);
    if (error)
        throw FileFailure("cannot write " + shown_.u8string() + ": " + error.message());
    temporary_.clear();
}

} // namespace ai2048
