#include "proc/signals.hpp"

#include <signal.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>

#include "proc/formats.hpp"

namespace proc {
namespace {

std::error_code last_error() { return {errno, std::generic_category()}; }

bool is_same_process(std::uint64_t number, std::uint64_t start_ticks) {
    std::ifstream file("/proc/" + std::to_string(number) + "/stat", std::ios::binary);
    const std::string content{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    return parse_process_stat(content).start_ticks == start_ticks;
}

}  // namespace

std::error_code send_signal(std::uint64_t number, std::uint64_t start_ticks, int signal) {
    const std::error_code ended(ESRCH, std::generic_category());
    if (number == 0 || number > static_cast<std::uint64_t>(std::numeric_limits<pid_t>::max())) return ended;
    const auto process = static_cast<pid_t>(number);

#if defined(SYS_pidfd_open) && defined(SYS_pidfd_send_signal)
    // A handle for the process is taken first and the process checked afterwards. The handle stays with this process,
    // so the signal cannot reach another one that gets the same number in between.
    const auto handle = static_cast<int>(syscall(SYS_pidfd_open, process, 0));
    if (handle >= 0) {
        std::error_code result = ended;
        if (is_same_process(number, start_ticks)) {
            result = syscall(SYS_pidfd_send_signal, handle, signal, nullptr, 0) == 0 ? std::error_code() : last_error();
        }
        close(handle);
        return result;
    }
    if (errno == ESRCH) return ended;
#endif
    if (!is_same_process(number, start_ticks)) return ended;
    return kill(process, signal) == 0 ? std::error_code() : last_error();
}

}  // namespace proc
