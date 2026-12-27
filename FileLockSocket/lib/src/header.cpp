#include "filelock/header.hpp"

#include "filelock/failure.hpp"

#include <algorithm>
#include <string>

namespace filelock {
namespace {

enum Offset : std::size_t {
    kVersionAt = 8,
    kKdfAt = 9,
    kCipherAt = 10,
    kFlagsAt = 11,
    kLog2NAt = 12,
    kRAt = 13,
    kPAt = 14,
    kChunkAt = 15,
    kSaltAt = 16,
    kPrefixAt = 48,
    kReservedAt = 55,
};

constexpr std::uint8_t kKdfScrypt = 1;
constexpr std::uint8_t kCipherAes256Gcm = 1;

[[noreturn]] void refuse(const std::string& message) { throw Failure(Reason::Unsupported, message); }

void requireKnown(const char* field, std::uint8_t value, std::uint8_t known)
{
    if (value == 0)
        refuse(std::string("the header is malformed: ") + field + " 0 does not exist");
    if (value > known)
        refuse(std::string("made by a newer version of this program: ") + field + " " + std::to_string(value) +
               " is not known here");
}

void requireRange(const char* field, unsigned value, unsigned low, unsigned high)
{
    if (value < low || value > high)
        refuse(std::string("the ") + field + " is " + std::to_string(value) + "; accepted are " + std::to_string(low) +
               " to " + std::to_string(high));
}

} // namespace

bool hasMagic(ByteView start)
{
    return start.size >= kMagic.size() && std::equal(kMagic.begin(), kMagic.end(), start.data);
}

void requireWithin(const HeaderFields& fields, const ReadLimits& limits)
{
    requireRange("scrypt cost exponent", fields.cost.log2N, limits.minLog2N, limits.maxLog2N);
    requireRange("scrypt block size", fields.cost.r, 1, limits.maxR);
    requireRange("scrypt parallelism", fields.cost.p, 1, limits.maxP);
    requireRange("chunk size exponent", fields.chunkLog2, limits.minChunkLog2, limits.maxChunkLog2);
    if (fields.cost.memory() > limits.maxKdfMemory) {
        constexpr std::uint64_t mib = 1 << 20;
        refuse("deriving the key needs " + std::to_string((fields.cost.memory() + mib - 1) / mib) +
               " MiB of memory, more than the accepted " + std::to_string(limits.maxKdfMemory / mib) + " MiB");
    }
}

HeaderFields decodeHeader(const RawHeader& raw, const ReadLimits& limits)
{
    if (!hasMagic(raw))
        refuse("this is not a container of this program (wrong first bytes)");
    requireKnown("format version", raw[kVersionAt], kFormatVersion);
    requireKnown("key derivation", raw[kKdfAt], kKdfScrypt);
    requireKnown("cipher", raw[kCipherAt], kCipherAes256Gcm);
    if (raw[kFlagsAt] != 0 || !allZero(ByteView(raw).part(kReservedAt, kHeaderMacOffset - kReservedAt)))
        refuse("the header is malformed: a reserved byte is not zero");

    HeaderFields fields;
    fields.cost = {raw[kLog2NAt], raw[kRAt], raw[kPAt]};
    fields.chunkLog2 = raw[kChunkAt];
    requireWithin(fields, limits);
    std::copy_n(raw.begin() + kSaltAt, fields.salt.size(), fields.salt.begin());
    std::copy_n(raw.begin() + kPrefixAt, fields.noncePrefix.size(), fields.noncePrefix.begin());
    return fields;
}

ContainerKeys deriveKeys(ByteView password, const HeaderFields& fields)
{
    const SecretBytes both = scrypt(password, fields.salt, fields.cost, 64);
    const ByteView view = both;
    return {SecretBytes(view.part(0, 32)), SecretBytes(view.part(32, 32))};
}

RawHeader encodeHeader(const HeaderFields& fields, ByteView macKey)
{
    RawHeader raw{};
    std::copy(kMagic.begin(), kMagic.end(), raw.begin());
    raw[kVersionAt] = kFormatVersion;
    raw[kKdfAt] = kKdfScrypt;
    raw[kCipherAt] = kCipherAes256Gcm;
    raw[kLog2NAt] = fields.cost.log2N;
    raw[kRAt] = fields.cost.r;
    raw[kPAt] = fields.cost.p;
    raw[kChunkAt] = fields.chunkLog2;
    std::copy(fields.salt.begin(), fields.salt.end(), raw.begin() + kSaltAt);
    std::copy(fields.noncePrefix.begin(), fields.noncePrefix.end(), raw.begin() + kPrefixAt);
    const Digest mac = HmacSha256(macKey).add(ByteView(raw).part(0, kHeaderMacOffset)).finish();
    std::copy(mac.begin(), mac.end(), raw.begin() + kHeaderMacOffset);
    return raw;
}

bool headerIsAuthentic(const RawHeader& raw, ByteView macKey)
{
    const Digest expected = HmacSha256(macKey).add(ByteView(raw).part(0, kHeaderMacOffset)).finish();
    return sameBytes(expected, ByteView(raw).part(kHeaderMacOffset, expected.size()));
}

} // namespace filelock
