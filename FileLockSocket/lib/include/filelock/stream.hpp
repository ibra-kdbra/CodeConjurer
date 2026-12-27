// Where bytes come from and go to. The formats are written against these two interfaces, so files, sockets
// and test buffers all take the same path.
#pragma once

#include "filelock/bytes.hpp"

#include <cstdint>
#include <functional>

namespace filelock {

class ByteSource {
public:
    virtual ~ByteSource() = default;
    /// Fills `into` completely unless the data ends first; a short count means the end was reached.
    virtual std::size_t read(MutableBytes into) = 0;
};

class ByteSink {
public:
    virtual ~ByteSink() = default;
    /// Takes all of `data` or throws.
    virtual void write(ByteView data) = 0;
};

/// Called with the number of content bytes handled so far.
using Progress = std::function<void(std::uint64_t)>;

/// A request to stop, seen as a descriptor that becomes readable and stays so. The program uses a signalfd.
class Interrupt {
public:
    Interrupt() = default;
    explicit Interrupt(int fd) : fd_(fd) {}
    int fd() const { return fd_; } // -1: never interrupted
    bool raised() const;
    /// Throws Failure(Reason::Interrupted) if a stop was requested.
    void check() const;

private:
    int fd_ = -1;
};

} // namespace filelock
