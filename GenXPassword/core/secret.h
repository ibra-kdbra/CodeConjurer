#ifndef GENX_SECRET_H
#define GENX_SECRET_H

#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

namespace genx {

// Overwrites memory in a way the optimiser may not drop.
void secureWipe(void *data, std::size_t size) noexcept;

// Wipes every block before it is freed, which also covers the old block when a vector grows.
template <class T>
struct WipingAllocator
{
    using value_type = T;

    WipingAllocator() noexcept = default;
    template <class U>
    WipingAllocator(const WipingAllocator<U> &) noexcept { }

    T *allocate(std::size_t n) { return std::allocator<T>{}.allocate(n); }
    void deallocate(T *p, std::size_t n) noexcept
    {
        secureWipe(p, n * sizeof(T));
        std::allocator<T>{}.deallocate(p, n);
    }

    template <class U>
    bool operator==(const WipingAllocator<U> &) const noexcept { return true; }
    template <class U>
    bool operator!=(const WipingAllocator<U> &) const noexcept { return false; }
};

template <class T>
using SecretVector = std::vector<T, WipingAllocator<T>>;

// Text that is wiped when it goes away. std::string is not used on purpose: short strings live
// inside the object itself, where no allocator could wipe them.
class SecretString
{
public:
    SecretString() = default;

    void append(std::string_view text) { bytes.insert(bytes.end(), text.begin(), text.end()); }
    void reserve(std::size_t size) { bytes.reserve(size); }

    std::string_view view() const noexcept { return { bytes.data(), bytes.size() }; }
    std::size_t size() const noexcept { return bytes.size(); }
    bool empty() const noexcept { return bytes.empty(); }

private:
    SecretVector<char> bytes;
};

} // namespace genx

#endif
