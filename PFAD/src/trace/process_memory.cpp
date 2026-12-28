#include "trace/process_memory.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/ptrace.h>
#include <sys/uio.h>
#include <unistd.h>

namespace calltrace {

namespace {

constexpr std::uint64_t pageSize = 4096;
constexpr std::uint64_t endOfUserSpace = std::uint64_t{1} << 47;

}  // namespace

MemoryFile::MemoryFile(pid_t pid)
    : descriptor_(::open(("/proc/" + std::to_string(pid) + "/mem").c_str(), O_RDWR | O_CLOEXEC)) {}

MemoryFile::~MemoryFile() {
    if (descriptor_ >= 0) ::close(descriptor_);
}

std::size_t MemoryFile::read(std::uint64_t address, void* out, std::size_t size) const {
    if (descriptor_ < 0) return 0;
    std::size_t done = 0;
    while (done < size) {
        const ssize_t count =
            pread(descriptor_, static_cast<char*>(out) + done, size - done, static_cast<off_t>(address + done));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        done += static_cast<std::size_t>(count);
    }
    return done;
}

std::size_t MemoryFile::write(std::uint64_t address, const void* data, std::size_t size) const {
    if (descriptor_ < 0) return 0;
    std::size_t done = 0;
    while (done < size) {
        const ssize_t count = pwrite(descriptor_, static_cast<const char*>(data) + done, size - done,
                                     static_cast<off_t>(address + done));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        done += static_cast<std::size_t>(count);
    }
    return done;
}

std::size_t ProcessMemory::read(std::uint64_t address, void* out, std::size_t size) const {
    if (address >= endOfUserSpace) return 0;
    size = static_cast<std::size_t>(std::min<std::uint64_t>(size, endOfUserSpace - address));
    std::size_t done = 0;
    while (done < size) {
        // One piece for each page: the system copies whole pieces only.
        constexpr std::size_t mostPieces = 64;
        iovec remote[mostPieces];
        std::size_t pieces = 0;
        std::size_t planned = 0;
        while (pieces < mostPieces && done + planned < size) {
            const std::uint64_t start = address + done + planned;
            const std::size_t length = static_cast<std::size_t>(
                std::min<std::uint64_t>(pageSize - start % pageSize, size - done - planned));
            remote[pieces].iov_base = reinterpret_cast<void*>(start);
            remote[pieces].iov_len = length;
            ++pieces;
            planned += length;
        }
        iovec local{static_cast<char*>(out) + done, planned};
        const ssize_t count = process_vm_readv(pid_, &local, 1, remote, pieces, 0);
        if (count < 0) {
            // Not available everywhere, for example in some containers.
            if (errno != EFAULT) done += file_.read(address + done, static_cast<char*>(out) + done, size - done);
            break;
        }
        done += static_cast<std::size_t>(count);
        if (static_cast<std::size_t>(count) < planned) break;
    }
    return done;
}

bool ProcessMemory::writeData(pid_t pid, std::uint64_t address, const void* data, std::size_t size) {
    iovec local{const_cast<void*>(data), size};
    iovec remote{reinterpret_cast<void*>(address), size};
    return process_vm_writev(pid, &local, 1, &remote, 1, 0) == static_cast<ssize_t>(size);
}

bool ProcessMemory::writeCode(const MemoryFile& file, pid_t stopped, std::uint64_t address, const void* data,
                              std::size_t size) {
    if (file.write(address, data, size) == size) return true;
    // A system can forbid writing to protected memory in this way; the way of debuggers may still be open.
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    for (std::size_t done = 0; done < size;) {
        const std::uint64_t place = address + done;
        const std::uint64_t aligned = place & ~std::uint64_t{7};
        errno = 0;
        long word = ptrace(PTRACE_PEEKTEXT, stopped, reinterpret_cast<void*>(aligned), nullptr);
        if (errno != 0) return false;
        const std::size_t first = static_cast<std::size_t>(place - aligned);
        const std::size_t count = std::min(size - done, sizeof word - first);
        std::memcpy(reinterpret_cast<char*>(&word) + first, bytes + done, count);
        if (ptrace(PTRACE_POKETEXT, stopped, reinterpret_cast<void*>(aligned), reinterpret_cast<void*>(word)) != 0)
            return false;
        done += count;
    }
    return true;
}

}  // namespace calltrace
