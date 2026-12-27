#include "filelock/legacy.hpp"

#include "filelock/crypto.hpp"
#include "filelock/failure.hpp"
#include "filelock/header.hpp"

#include <algorithm>
#include <string_view>

namespace filelock {
namespace {

constexpr std::size_t kIvSize = 12;
constexpr std::size_t kDigestSize = 32;
constexpr std::size_t kBlockSize = 65536;
constexpr unsigned kIterations = 4096;
constexpr std::string_view kSalt = "SodiumChloride";

/// The length field is a signed number, least significant byte first.
std::int64_t storedLength(const LegacyPrefix& start)
{
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i)
        value |= std::uint32_t{start[kIvSize + i]} << (8 * i);
    return value <= 0x7fffffffu ? std::int64_t{value} : std::int64_t{value} - (std::int64_t{1} << 32);
}

bool isWhiteSpace(std::uint8_t c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

} // namespace

bool looksLegacy(const LegacyPrefix& start, std::uint64_t fileSize)
{
    const std::int64_t length = storedLength(start);
    return length >= static_cast<std::int64_t>(kDigestSize) &&
           fileSize == kLegacyPrefixSize + static_cast<std::uint64_t>(length);
}

LegacyPassword legacyPassword(ByteView typed)
{
    const std::uint8_t* const end = typed.data + typed.size;
    const std::uint8_t* const first = std::find_if_not(typed.data, end, isWhiteSpace);
    const std::uint8_t* const last = std::find_if(first, end, isWhiteSpace);
    LegacyPassword password;
    password.effective = SecretBytes(ByteView(first, static_cast<std::size_t>(last - first)));
    password.shortened = password.effective.size() != typed.size;
    return password;
}

LegacyReader::LegacyReader(InputFile& container) : container_(container)
{
    if (!container.isRegular())
        throw Failure(Reason::System, "files of the old format are read from regular files only");
    LegacyPrefix start{};
    const std::size_t got = container.read(start);
    if (hasMagic(ByteView(start).part(0, got)))
        throw Failure(Reason::Unsupported, "this container has the current format; decrypt it without --legacy");
    if (got != start.size() || !looksLegacy(start, container.size().value_or(0)))
        throw Failure(Reason::Damaged, "this is not a complete file of the old format: its length field does not "
                                       "match its size");
    contentSize_ = *container.size() - kLegacyPrefixSize - kDigestSize;
    std::copy_n(start.begin(), kIvSize, counterBlock_.begin());
    counterBlock_[15] = 2; // where the counter of AES-GCM stands for the first block of data
}

void LegacyReader::readContent(ByteView effectivePassword, ByteSink& content, const Progress& progress)
{
    const SecretBytes key = pbkdf2HmacSha3(effectivePassword, ByteView(kSalt), kIterations, 32);
    Aes256Ctr stream(key, counterBlock_);
    Sha3 digest;
    SecretBytes block(kBlockSize);
    const auto next = [&](std::size_t size) {
        const MutableBytes part = block.all().part(0, size);
        if (container_.read(part) != size)
            throw Failure(Reason::Damaged, "the data ends too early");
        stream.apply(part, part);
        return ByteView(part);
    };

    for (std::uint64_t left = contentSize_; left != 0;) {
        const ByteView plain = next(static_cast<std::size_t>(std::min<std::uint64_t>(left, kBlockSize)));
        digest.add(plain);
        content.write(plain);
        left -= plain.size;
        if (progress)
            progress(contentSize_ - left);
    }
    const ByteView stored = next(kDigestSize);
    if (!sameBytes(stored, digest.finish()))
        throw Failure(Reason::Damaged, "wrong password or damaged data");
    if (container_.read(block.all().part(0, 1)) != 0)
        throw Failure(Reason::Damaged, "there is data behind the end of the container");
}

} // namespace filelock
