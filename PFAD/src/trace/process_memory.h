// Memory of a process that is being traced.
#pragma once

#include "values/memory.h"

#include <cstdint>
#include <sys/types.h>

namespace calltrace {

// The connection through /proc/PID/mem, which can also change machine code.
class MemoryFile {
public:
    explicit MemoryFile(pid_t pid);
    ~MemoryFile();
    MemoryFile(const MemoryFile&) = delete;
    MemoryFile& operator=(const MemoryFile&) = delete;

    std::size_t read(std::uint64_t address, void* out, std::size_t size) const;
    std::size_t write(std::uint64_t address, const void* data, std::size_t size) const;

private:
    int descriptor_ = -1;
};

class ProcessMemory : public Memory {
public:
    ProcessMemory(pid_t pid, const MemoryFile& file) : pid_(pid), file_(file) {}

    std::size_t read(std::uint64_t address, void* out, std::size_t size) const override;

    // Writes data as the program itself would: false if the program may not write there.
    static bool writeData(pid_t pid, std::uint64_t address, const void* data, std::size_t size);

    // Changes machine code. `stopped` is a thread of the process that is stopped at the moment.
    static bool writeCode(const MemoryFile& file, pid_t stopped, std::uint64_t address, const void* data,
                          std::size_t size);

private:
    pid_t pid_;
    const MemoryFile& file_;
};

}  // namespace calltrace
