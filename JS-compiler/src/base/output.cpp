#include "base/output.h"

#include "base/fault.h"

#include <cerrno>
#include <cstring>
#include <poll.h>
#include <unistd.h>

namespace jsteps {

bool canRepeat(int descriptor, bool writing) {
    if (errno != EAGAIN) {
        return errno == EINTR;
    }
    pollfd state{descriptor, static_cast<short>(writing ? POLLOUT : POLLIN), 0};
    return ::poll(&state, 1, -1) >= 0 || errno == EINTR;
}

FileOutput::FileOutput(int descriptor, std::string name, bool eachLine)
    : descriptor_(descriptor), name_(std::move(name)), eachLine_(eachLine) {}

void FileOutput::write(std::string_view text) {
    constexpr std::size_t kFull = 64 * 1024;
    buffer_.append(text);
    if (buffer_.size() >= kFull || (eachLine_ && text.find('\n') != std::string_view::npos)) {
        flush();
    }
}

void FileOutput::flush() {
    std::size_t done = 0;
    while (done < buffer_.size()) {
        const ssize_t count = ::write(descriptor_, buffer_.data() + done, buffer_.size() - done);
        if (count < 0 && canRepeat(descriptor_, true)) {
            continue;
        }
        if (count < 0) {
            const int reason = errno;
            buffer_.clear();
            throw FileError("cannot write to " + name_ + ": " + std::strerror(reason));
        }
        done += static_cast<std::size_t>(count);
    }
    buffer_.clear();
}

}  // namespace jsteps
