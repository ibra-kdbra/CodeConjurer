// The 96 public bytes in front of every container, the limits for reading them, and the keys they lead to.
#pragma once

#include "filelock/bytes.hpp"
#include "filelock/crypto.hpp"

#include <array>
#include <cstdint>
#include <limits>

namespace filelock {

inline constexpr std::size_t kHeaderSize = 96;
inline constexpr std::size_t kHeaderMacOffset = 64;
inline constexpr std::uint8_t kFormatVersion = 1;
inline constexpr std::array<std::uint8_t, 8> kMagic{'F', 'L', 'S', 'O', 'C', 'K', '\r', '\n'};
inline constexpr std::uint8_t kDefaultChunkLog2 = 16;

using RawHeader = std::array<std::uint8_t, kHeaderSize>;
using Salt = std::array<std::uint8_t, 32>;
using NoncePrefix = std::array<std::uint8_t, 7>;

struct HeaderFields {
    ScryptCost cost;
    std::uint8_t chunkLog2 = kDefaultChunkLog2;
    Salt salt{};
    NoncePrefix noncePrefix{};

    std::size_t chunkSize() const { return std::size_t{1} << chunkLog2; }
};

/// What a reader accepts. A header is a stranger's data until its MAC has been checked, and checking the MAC
/// already costs the memory and time the header asks for.
struct ReadLimits {
    static constexpr std::uint64_t kNoSizeLimit = std::numeric_limits<std::uint64_t>::max();

    std::uint8_t minLog2N = 14;
    std::uint8_t maxLog2N = 20;
    std::uint8_t maxR = 16;
    std::uint8_t maxP = 4;
    std::uint8_t minChunkLog2 = 12;
    std::uint8_t maxChunkLog2 = 20;
    std::uint64_t maxKdfMemory = std::uint64_t{256} << 20;
    std::uint64_t maxContent = kNoSizeLimit;
};

struct ContainerKeys {
    SecretBytes encryption;
    SecretBytes mac;
};

bool hasMagic(ByteView start);

/// Refuses cost parameters and chunk sizes outside of `limits`, naming the field.
void requireWithin(const HeaderFields& fields, const ReadLimits& limits);

/// Reads the fields and refuses, before anything is allocated or derived, whatever `limits` do not allow.
/// The result is NOT authenticated.
HeaderFields decodeHeader(const RawHeader& raw, const ReadLimits& limits);

ContainerKeys deriveKeys(ByteView password, const HeaderFields& fields);

/// Header for a container that is about to be written.
RawHeader encodeHeader(const HeaderFields& fields, ByteView macKey);

/// Constant-time check of the MAC in the header.
bool headerIsAuthentic(const RawHeader& raw, ByteView macKey);

} // namespace filelock
