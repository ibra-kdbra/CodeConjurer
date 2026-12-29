// Owner of a file descriptor.
#pragma once

#include <unistd.h>

#include <utility>

namespace cgen {

class Descriptor {
public:
    Descriptor() = default;
    explicit Descriptor(int descriptor) : descriptor_(descriptor) {}
    Descriptor(Descriptor&& other) noexcept : descriptor_(std::exchange(other.descriptor_, -1)) {}
    Descriptor& operator=(Descriptor&& other) noexcept {
        if (this != &other) {
            reset();
            descriptor_ = std::exchange(other.descriptor_, -1);
        }
        return *this;
    }
    ~Descriptor() { reset(); }

    int get() const { return descriptor_; }
    explicit operator bool() const { return descriptor_ >= 0; }

    int release() { return std::exchange(descriptor_, -1); }

    // Closes the file and returns false if the system reports an error, such as a full disk.
    bool close() { return ::close(std::exchange(descriptor_, -1)) == 0; }

private:
    void reset() {
        if (descriptor_ >= 0) {
            ::close(descriptor_);
        }
        descriptor_ = -1;
    }

    int descriptor_ = -1;
};

}  // namespace cgen
