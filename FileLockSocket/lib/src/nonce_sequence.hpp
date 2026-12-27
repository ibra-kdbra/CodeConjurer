// Private to the library and its tests: the nonces of the STREAM construction.
#pragma once

#include "filelock/failure.hpp"
#include "filelock/header.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace filelock {

enum class PartKind : std::uint8_t { Chunk = 0, LastChunk = 1, Metadata = 2 };

inline Nonce makeNonce(const NoncePrefix& prefix, std::uint32_t counter, PartKind kind)
{
    Nonce nonce{};
    std::copy(prefix.begin(), prefix.end(), nonce.begin());
    storeBigEndian(counter, MutableBytes(nonce).part(prefix.size(), 4));
    nonce[11] = static_cast<std::uint8_t>(kind);
    return nonce;
}

/// Hands out each counter value once and stops for good after the largest one. A repeated nonce would undo the
/// encryption, so there is no way to set the counter back.
class NonceSequence {
public:
    static constexpr std::uint64_t kMaxChunks = std::uint64_t{1} << 32;

    explicit NonceSequence(const NoncePrefix& prefix, std::uint64_t first = 0) : prefix_(prefix), next_(first) {}

    Nonce next(PartKind kind)
    {
        if (next_ >= kMaxChunks)
            throw Failure(Reason::TooLarge, "the content is too large for one container");
        return makeNonce(prefix_, static_cast<std::uint32_t>(next_++), kind);
    }

private:
    NoncePrefix prefix_;
    std::uint64_t next_;
};

} // namespace filelock
