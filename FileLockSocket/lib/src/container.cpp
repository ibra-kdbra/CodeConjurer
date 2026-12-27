#include "filelock/container.hpp"

#include "filelock/failure.hpp"
#include "nonce_sequence.hpp"
#include "test_access.hpp"

#include <algorithm>
#include <cstring>
#include <utility>

namespace filelock {
namespace {

constexpr std::size_t kNameAt = 1;
constexpr std::size_t kSizeAt = 256;
constexpr std::size_t kReservedAt = 264;
constexpr std::uint64_t kUnknownSize = ~std::uint64_t{0};

[[noreturn]] void refuse(const std::string& message) { throw Failure(Reason::Damaged, message); }

[[noreturn]] void refuseSource()
{
    throw Failure(Reason::System, "the input is not as long as the system said; it was changed meanwhile, or it is a "
                                  "special file, which can be read through a pipe instead");
}

void requireAuthentic(const RawHeader& raw, const ContainerKeys& keys)
{
    if (!headerIsAuthentic(raw, keys.mac))
        throw Failure(Reason::WrongKey, "wrong password or damaged header");
}

std::uint64_t chunkCount(std::uint64_t content, std::size_t chunkSize)
{
    return content == 0 ? 1 : (content - 1) / chunkSize + 1;
}

SecretBytes encodeMetadata(const Metadata& metadata)
{
    if (metadata.name.size() > kMaxNameLength)
        throw Failure(Reason::Usage, "the name of the input is longer than 255 bytes");
    SecretBytes plain(kMetadataSize);
    plain[0] = static_cast<std::uint8_t>(metadata.name.size());
    std::memcpy(plain.data() + kNameAt, metadata.name.data(), metadata.name.size());
    storeBigEndian(metadata.size.value_or(kUnknownSize), plain.all().part(kSizeAt, 8));
    return plain;
}

Metadata decodeMetadata(ByteView plain)
{
    const std::size_t length = plain.data[0];
    const std::size_t paddingAt = kNameAt + length;
    if (!allZero(plain.part(paddingAt, kSizeAt - paddingAt)) ||
        !allZero(plain.part(kReservedAt, kMetadataSize - kReservedAt)))
        refuse("the metadata is malformed: padding is not zero");
    Metadata metadata;
    metadata.name.assign(reinterpret_cast<const char*>(plain.data) + kNameAt, length);
    const std::uint64_t size = loadBigEndian(plain.part(kSizeAt, 8));
    if (size != kUnknownSize)
        metadata.size = size;
    return metadata;
}

/// A window of one block and one byte. The extra byte tells whether another block follows, which has to be known
/// before the current one can be sealed or opened: the final block is marked in its nonce.
class BlockWindow {
public:
    BlockWindow(ByteSource& source, std::size_t blockSize)
        : source_(source), blockSize_(blockSize), buffer_(blockSize + 1)
    {
        filled_ = source_.read(buffer_.all());
    }

    bool isLast() const { return filled_ <= blockSize_; }
    ByteView block() const { return {buffer_.data(), std::min(filled_, blockSize_)}; }

    void advance()
    {
        buffer_[0] = buffer_[blockSize_];
        filled_ = 1 + source_.read(buffer_.all().part(1, blockSize_));
    }

private:
    ByteSource& source_;
    std::size_t blockSize_;
    SecretBytes buffer_;
    std::size_t filled_ = 0;
};

Tag tagOf(ByteView sealed)
{
    Tag tag;
    std::copy_n(sealed.data + sealed.size - tag.size(), tag.size(), tag.begin());
    return tag;
}

} // namespace

KeyedHeader::KeyedHeader(const HeaderFields& fields, const RawHeader& raw, ContainerKeys keys)
    : fields_(fields), raw_(raw), keys_(std::move(keys))
{
}

KeyedHeader KeyedHeader::create(ByteView password, const WriteSettings& settings)
{
    HeaderFields fields;
    fields.cost = settings.cost;
    fields.chunkLog2 = settings.chunkLog2;
    ReadLimits writable; // a cheap derivation is for tests, an expensive one is the caller's decision
    writable.minLog2N = 1;
    writable.maxKdfMemory = ~std::uint64_t{0};
    requireWithin(fields, writable);
    fillRandom(fields.salt);
    fillRandom(fields.noncePrefix);
    ContainerKeys keys = deriveKeys(password, fields);
    const RawHeader raw = encodeHeader(fields, keys.mac);
    return KeyedHeader(fields, raw, std::move(keys));
}

KeyedHeader KeyedHeader::unlock(const RawHeader& raw, ByteView password, const ReadLimits& limits)
{
    const HeaderFields fields = decodeHeader(raw, limits);
    ContainerKeys keys = deriveKeys(password, fields);
    requireAuthentic(raw, keys);
    return KeyedHeader(fields, raw, std::move(keys));
}

KeyedHeader test_access::Factory::withFixedRandomness(ByteView password, const HeaderFields& fields)
{
    ContainerKeys keys = deriveKeys(password, fields);
    const RawHeader raw = encodeHeader(fields, keys.mac);
    return KeyedHeader(fields, raw, std::move(keys));
}

KeyedHeader test_access::Factory::withKnownKeys(const RawHeader& raw, const ReadLimits& limits,
                                                const ContainerKeys& keys)
{
    const HeaderFields fields = decodeHeader(raw, limits);
    requireAuthentic(raw, keys);
    return KeyedHeader(fields, raw, {SecretBytes(ByteView(keys.encryption)), SecretBytes(ByteView(keys.mac))});
}

std::uint64_t containerSize(std::uint64_t content, std::size_t chunkSize)
{
    return kHeaderSize + kSealedMetadataSize + content + kTagSize * chunkCount(content, chunkSize);
}

std::optional<std::uint64_t> contentSize(std::uint64_t container, std::size_t chunkSize)
{
    constexpr std::uint64_t fixed = kHeaderSize + kSealedMetadataSize;
    if (container < fixed + kTagSize)
        return std::nullopt;
    const std::uint64_t sealed = container - fixed;
    const std::uint64_t chunks = (sealed - 1) / (chunkSize + kTagSize) + 1;
    if (sealed < chunks * kTagSize)
        return std::nullopt;
    const std::uint64_t content = sealed - chunks * kTagSize;
    // A remainder that has room for a tag but not for any content cannot occur behind a full chunk.
    if (containerSize(content, chunkSize) != container)
        return std::nullopt;
    return content;
}

ContentSummary sealContainer(const KeyedHeader& header, const Metadata& metadata, ByteSource& content,
                             ByteSink& container, const Progress& progress)
{
    const std::size_t chunkSize = header.fields().chunkSize();
    if (metadata.size && chunkCount(*metadata.size, chunkSize) > NonceSequence::kMaxChunks)
        throw Failure(Reason::TooLarge, "the content is too large for one container");

    // Look at the first block before anything is written: an input that ends within it has a known size after all.
    BlockWindow window(content, chunkSize);
    Metadata complete = metadata;
    if (!complete.size && window.isLast())
        complete.size = window.block().size;

    Aes256Gcm cipher(Aes256Gcm::Mode::Seal, header.keys().encryption, header.raw());
    const NoncePrefix& prefix = header.fields().noncePrefix;
    std::vector<std::uint8_t> sealed(chunkSize + kTagSize);
    const auto put = [&](const Nonce& nonce, ByteView plain) {
        const MutableBytes out(sealed.data(), plain.size + kTagSize);
        cipher.seal(nonce, plain, out);
        container.write(out);
        return tagOf(out);
    };

    container.write(header.raw());
    put(makeNonce(prefix, 0, PartKind::Metadata), encodeMetadata(complete));

    ContentSummary summary;
    for (NonceSequence nonces(prefix);; window.advance()) {
        const bool last = window.isLast();
        summary.bytes += window.block().size;
        // The final chunk makes the container valid, so this has to be settled before it is written.
        if (complete.size && (last ? summary.bytes != *complete.size : summary.bytes >= *complete.size))
            refuseSource();
        summary.lastTag = put(nonces.next(last ? PartKind::LastChunk : PartKind::Chunk), window.block());
        if (progress)
            progress(summary.bytes);
        if (last)
            return summary;
    }
}

ContainerReader::ContainerReader(const KeyedHeader& header, const ReadLimits& limits)
    : cipher_(Aes256Gcm::Mode::Open, header.keys().encryption, header.raw()),
      noncePrefix_(header.fields().noncePrefix), chunkSize_(header.fields().chunkSize()),
      maxContent_(limits.maxContent)
{
}

Metadata ContainerReader::readMetadata(ByteSource& container)
{
    std::array<std::uint8_t, kSealedMetadataSize> sealed;
    if (container.read(sealed) != sealed.size())
        refuse("the data ends within the metadata; it was cut off");
    SecretBytes plain(kMetadataSize);
    if (!cipher_.open(makeNonce(noncePrefix_, 0, PartKind::Metadata), sealed, plain.all()))
        refuse("the metadata was damaged or modified");
    Metadata metadata = decodeMetadata(plain);
    if (metadata.size && *metadata.size > maxContent_)
        throw Failure(Reason::TooLarge, "the content has " + std::to_string(*metadata.size) +
                                            " bytes, more than the accepted " + std::to_string(maxContent_));
    declaredSize_ = metadata.size;
    return metadata;
}

ContentSummary ContainerReader::readContent(ByteSource& container, ByteSink& content, const Progress& progress)
{
    BlockWindow window(container, chunkSize_ + kTagSize);
    SecretBytes plain(chunkSize_);
    ContentSummary summary;
    for (NonceSequence nonces(noncePrefix_);; window.advance()) {
        const bool last = window.isLast();
        const ByteView sealed = window.block();
        const auto where = [&] { return "chunk " + std::to_string(summary.bytes / chunkSize_ + 1); };
        if (sealed.size < kTagSize)
            refuse("the data ends within " + where() + "; it was cut off");
        const MutableBytes opened(plain.data(), sealed.size - kTagSize);
        if (opened.size == 0 && summary.bytes != 0)
            refuse("the data ends with an empty chunk; it was modified");
        if (!cipher_.open(nonces.next(last ? PartKind::LastChunk : PartKind::Chunk), sealed, opened))
            refuse(where() + (last ? " was damaged or modified, or the data was cut off" : " was damaged or modified"));

        summary.bytes += opened.size;
        if (summary.bytes > maxContent_)
            throw Failure(Reason::TooLarge,
                          "the content has more than the accepted " + std::to_string(maxContent_) + " bytes");
        if (declaredSize_ && (last ? summary.bytes != *declaredSize_ : summary.bytes >= *declaredSize_))
            refuse("the content does not have the declared size");
        content.write(opened);
        if (progress)
            progress(summary.bytes);
        if (last) {
            summary.lastTag = tagOf(sealed);
            return summary;
        }
    }
}

} // namespace filelock
