#include "output.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

#include "stop.hpp"

namespace app {

namespace {
constexpr std::size_t block_size = std::size_t{1} << 18;
constexpr std::size_t longest_line = std::size_t{1} << 26;
}  // namespace

void occupy_standard_descriptors() noexcept {
    for (const int descriptor : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) {
        if (::fcntl(descriptor, F_GETFD) == -1 && errno == EBADF) {
            // open() returns the lowest free number, which is this one. The direction is the wrong one on purpose.
            if (::open("/dev/null", descriptor == STDIN_FILENO ? O_WRONLY : O_RDONLY) < 0) return;
        }
    }
}

Output::Output(const std::string& path)
    : name_(path.empty() ? "standard output" : "'" + path + "'"),
      descriptor_(path.empty() ? STDOUT_FILENO : ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666)),
      owned_(!path.empty()),
      storage_(block_size, '\0'),
      buffer_(storage_.data()),
      capacity_(storage_.size()) {
    if (descriptor_ < 0) throw FileError("cannot open " + name_ + ": " + std::strerror(errno));
}

Output::~Output() {
    if (owned_ && descriptor_ >= 0) ::close(descriptor_);
}

void Output::make_room(std::size_t size) {
    flush();
    if (size > capacity_) {
        storage_.assign(size, '\0');
        buffer_ = storage_.data();
        capacity_ = size;
    }
}

Output& Output::operator<<(std::string_view text) {
    char* out = room_for(text.size());
    advance_to(std::copy(text.begin(), text.end(), out));
    return *this;
}

Output& Output::operator<<(char c) {
    char* out = room_for(1);
    *out = c;
    advance_to(out + 1);
    return *this;
}

Output& Output::operator<<(std::uint64_t number) {
    char digits[20];
    char* first = digits + sizeof digits;
    do {
        *--first = static_cast<char>('0' + number % 10);
        number /= 10;
    } while (number != 0);
    return *this << std::string_view(first, static_cast<std::size_t>(digits + sizeof digits - first));
}

void Output::flush() {
    std::size_t written = 0;
    while (written < used_) {
        const ssize_t count = ::write(descriptor_, buffer_ + written, used_ - written);
        if (count >= 0) {
            written += static_cast<std::size_t>(count);
        } else if (errno != EINTR) {
            const int reason = errno;
            used_ = 0;
            if (reason == EPIPE) throw ReaderGone{};
            throw FileError("cannot write to " + name_ + ": " + std::strerror(reason));
        }
    }
    used_ = 0;
}

void Output::finish() {
    flush();
    if (!owned_) return;
    const int descriptor = descriptor_;
    descriptor_ = -1;
    if (::close(descriptor) != 0) throw FileError("cannot write to " + name_ + ": " + std::strerror(errno));
}

bool InputLines::next(std::string& line) {
    // Also between lines that are at hand already: short sequences end without a look at the flag.
    if (stop_flag()) {
        interrupted_ = true;
        return false;
    }
    for (std::size_t searched = position_;;) {
        const std::size_t end = buffer_.find('\n', searched);
        if (end != std::string::npos) {
            line.assign(buffer_, position_, end - position_);
            position_ = end + 1;
            ++number_;
            return true;
        }
        if (at_end_) {
            if (position_ == buffer_.size()) return false;
            line.assign(buffer_, position_, std::string::npos);
            position_ = buffer_.size();
            ++number_;
            return true;
        }
        buffer_.erase(0, position_);
        position_ = 0;
        searched = buffer_.size();
        if (searched > longest_line)
            throw FileError("standard input, line " + std::to_string(number_ + 1) + ": longer than 64 MiB");
        buffer_.resize(searched + block_size);
        ssize_t count = 0;
        do {
            count = ::read(STDIN_FILENO, buffer_.data() + searched, block_size);
        } while (count < 0 && errno == EINTR && !stop_flag());
        if (count < 0) {
            const int reason = errno;
            buffer_.clear();
            if (reason == EINTR) {
                interrupted_ = true;
                return false;
            }
            throw FileError(std::string("cannot read standard input: ") + std::strerror(reason));
        }
        buffer_.resize(searched + static_cast<std::size_t>(count));
        at_end_ = count == 0;
    }
}

}  // namespace app
