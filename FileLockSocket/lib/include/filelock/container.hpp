// Writing and reading containers as streams, in memory that does not depend on the size of the content.
#pragma once

#include "filelock/header.hpp"
#include "filelock/stream.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace filelock {

inline constexpr std::size_t kTagSize = Aes256Gcm::kTagSize;
inline constexpr std::size_t kMetadataSize = 272;
inline constexpr std::size_t kSealedMetadataSize = kMetadataSize + kTagSize;
inline constexpr std::size_t kMaxNameLength = 255;

struct Metadata {
    std::string name;                  // empty if the input had none
    std::optional<std::uint64_t> size; // empty if it was not known when writing began
};

struct WriteSettings {
    ScryptCost cost;
    std::uint8_t chunkLog2 = kDefaultChunkLog2;
};

struct ContentSummary {
    std::uint64_t bytes = 0;
    Tag lastTag{}; // tag of the final chunk; it depends on nothing but this container's last chunk
};

namespace test_access {
struct Factory;
}

/// A header together with the keys that belong to it. An object of this class exists only for a header that is
/// authentic: either it was just made here, or its MAC was checked.
class KeyedHeader {
public:
    /// New random salt and nonce prefix.
    static KeyedHeader create(ByteView password, const WriteSettings& settings = {});
    /// Checks the limits, derives the keys and checks the MAC, in this order.
    static KeyedHeader unlock(const RawHeader& raw, ByteView password, const ReadLimits& limits);

    const RawHeader& raw() const { return raw_; }
    const HeaderFields& fields() const { return fields_; }
    const ContainerKeys& keys() const { return keys_; }
    ByteView mac() const { return ByteView(raw_).part(kHeaderMacOffset, kHeaderSize - kHeaderMacOffset); }

private:
    friend struct test_access::Factory;
    KeyedHeader(const HeaderFields& fields, const RawHeader& raw, ContainerKeys keys);

    HeaderFields fields_;
    RawHeader raw_;
    ContainerKeys keys_;
};

/// Size of a container with `content` bytes of plaintext.
std::uint64_t containerSize(std::uint64_t content, std::size_t chunkSize);
/// Reverse of containerSize; empty if no content leads to exactly this size.
std::optional<std::uint64_t> contentSize(std::uint64_t container, std::size_t chunkSize);

/// Writes header, metadata and content. Throws if the source delivers another amount than metadata.size.
ContentSummary sealContainer(const KeyedHeader& header, const Metadata& metadata, ByteSource& content,
                             ByteSink& container, const Progress& progress = {});

/// Reads what follows the header: first readMetadata, then readContent, each exactly once.
class ContainerReader {
public:
    ContainerReader(const KeyedHeader& header, const ReadLimits& limits);

    Metadata readMetadata(ByteSource& container);

    /// Passes on verified chunks only. That each chunk is genuine does not mean that all of them have arrived:
    /// the content is complete once this function has returned, and must not be used before.
    ContentSummary readContent(ByteSource& container, ByteSink& content, const Progress& progress = {});

private:
    Aes256Gcm cipher_;
    NoncePrefix noncePrefix_;
    std::size_t chunkSize_;
    std::uint64_t maxContent_;
    std::optional<std::uint64_t> declaredSize_;
};

} // namespace filelock
