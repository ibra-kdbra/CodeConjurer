#include "report/output.h"

#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <system_error>
#include <unistd.h>

namespace calltrace {

Output::Output(const std::string& path)
    : descriptor_(::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666)), owned_(true) {
    if (descriptor_ < 0) throw std::system_error(errno, std::generic_category(), path);
}

Output::~Output() {
    if (owned_ && descriptor_ >= 0) ::close(descriptor_);
}

void Output::write(std::string_view text) {
    while (!text.empty() && error_ == 0) {
        const ssize_t count = ::write(descriptor_, text.data(), text.size());
        if (count >= 0) {
            text.remove_prefix(static_cast<std::size_t>(count));
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            // The terminal can be shared with a program that has switched it to non-blocking operation.
            pollfd waiting{descriptor_, POLLOUT, 0};
            ::poll(&waiting, 1, -1);
        } else if (errno != EINTR) {
            error_ = errno;
        }
    }
}

bool Output::isTerminal() const { return ::isatty(descriptor_) == 1; }

}  // namespace calltrace
