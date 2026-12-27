#include "filelock/bytes.hpp"

#include <openssl/crypto.h>

#include <cstring>
#include <new>
#include <utility>

namespace filelock {
namespace {

// The secure heap is small. Passwords and keys fit; chunks of content do not and use the ordinary heap.
constexpr std::size_t kLargestLockedBuffer = 2048;

} // namespace

void storeBigEndian(std::uint64_t value, MutableBytes out)
{
    for (std::size_t i = out.size; i-- > 0; value >>= 8)
        out.data[i] = static_cast<std::uint8_t>(value);
}

std::uint64_t loadBigEndian(ByteView in)
{
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < in.size; ++i)
        value = value << 8 | in.data[i];
    return value;
}

bool allZero(ByteView bytes)
{
    std::uint8_t seen = 0;
    for (std::size_t i = 0; i < bytes.size; ++i)
        seen |= bytes.data[i];
    return seen == 0;
}

std::string toHex(ByteView bytes)
{
    static const char digits[] = "0123456789abcdef";
    std::string text;
    text.reserve(bytes.size * 2);
    for (std::size_t i = 0; i < bytes.size; ++i) {
        text += digits[bytes.data[i] >> 4];
        text += digits[bytes.data[i] & 15];
    }
    return text;
}

SecretBytes::SecretBytes(std::size_t size) : size_(size), capacity_(size == 0 ? 1 : size)
{
    void* memory = capacity_ <= kLargestLockedBuffer ? OPENSSL_secure_zalloc(capacity_) : OPENSSL_zalloc(capacity_);
    if (memory == nullptr)
        throw std::bad_alloc();
    data_ = static_cast<std::uint8_t*>(memory);
}

SecretBytes::SecretBytes(ByteView content) : SecretBytes(content.size)
{
    if (content.size != 0)
        std::memcpy(data_, content.data, content.size);
}

SecretBytes::~SecretBytes()
{
    // Recognises memory from either heap, and wipes it before it is released.
    if (data_ != nullptr)
        OPENSSL_secure_clear_free(data_, capacity_);
}

SecretBytes::SecretBytes(SecretBytes&& other) noexcept
    : data_(std::exchange(other.data_, nullptr)), size_(std::exchange(other.size_, 0)),
      capacity_(std::exchange(other.capacity_, 0))
{
}

SecretBytes& SecretBytes::operator=(SecretBytes&& other) noexcept
{
    std::swap(data_, other.data_);
    std::swap(size_, other.size_);
    std::swap(capacity_, other.capacity_);
    return *this;
}

void SecretBytes::truncate(std::size_t size)
{
    if (size >= size_)
        return;
    OPENSSL_cleanse(data_ + size, size_ - size);
    size_ = size;
}

} // namespace filelock
