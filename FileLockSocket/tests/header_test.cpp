#include "support.hpp"

#include <random>

namespace filelock::test {
namespace {

/// The known header with one byte replaced. The MAC no longer fits, which decodeHeader does not look at.
RawHeader with(std::size_t at, std::uint8_t value)
{
    RawHeader raw = knownHeader().raw();
    raw[at] = value;
    return raw;
}

void expectRefused(const RawHeader& raw, const std::string& mention, const ReadLimits& limits = testLimits())
{
    std::string message;
    EXPECT_EQ(reasonOf([&] { decodeHeader(raw, limits); }, &message), Reason::Unsupported) << mention;
    EXPECT_NE(message.find(mention), std::string::npos) << "message: " << message;
}

TEST(Header, LayoutIsAsDocumented)
{
    EXPECT_EQ(toHex(ByteView(knownHeader().raw()).part(0, 64)),
              "464c534f434b0d0a"                                                 // magic
              "01010100"                                                         // version, scrypt, AES-256-GCM, 0
              "0a08010c"                                                         // N = 2^10, r, p, chunks of 2^12
              "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f" // salt
              "a0a1a2a3a4a5a6"                                                   // nonce prefix
              "000000000000000000");                                             // reserved
}

TEST(Header, DefaultsForWriting)
{
    const WriteSettings settings;
    EXPECT_EQ(settings.cost.log2N, 17);
    EXPECT_EQ(settings.cost.r, 8);
    EXPECT_EQ(settings.cost.p, 1);
    EXPECT_EQ(settings.cost.memory(), std::uint64_t{128} << 20);
    EXPECT_EQ(settings.chunkLog2, 16);
}

TEST(Header, WrongMagic)
{
    for (std::size_t at = 0; at < 8; ++at)
        expectRefused(with(at, static_cast<std::uint8_t>(knownHeader().raw()[at] ^ 0x20)), "not a container");
}

TEST(Header, UnknownVersionsAndAlgorithms)
{
    expectRefused(with(8, 2), "newer version of this program: format version 2");
    expectRefused(with(9, 2), "newer version of this program: key derivation 2");
    expectRefused(with(10, 7), "newer version of this program: cipher 7");
    expectRefused(with(8, 0), "malformed");
    expectRefused(with(9, 0), "malformed");
    expectRefused(with(10, 0), "malformed");
}

TEST(Header, EveryReservedByteMustBeZero)
{
    expectRefused(with(11, 1), "reserved");
    for (std::size_t at = 55; at < 64; ++at)
        expectRefused(with(at, 1), "reserved");
}

TEST(Header, LimitsOfTheProgram)
{
    ReadLimits limits; // as used by the program, but without the limit on memory
    limits.maxKdfMemory = ~std::uint64_t{0};
    const struct {
        std::size_t at;
        int low;
        int high;
        const char* mention;
    } fields[] = {{12, 14, 20, "cost exponent"}, {13, 1, 16, "block size"}, {14, 1, 4, "parallelism"},
                  {15, 12, 20, "chunk size exponent"}};
    for (const auto& field : fields)
        for (int value = 0; value < 256; ++value) {
            RawHeader raw = with(12, 14);
            raw[field.at] = static_cast<std::uint8_t>(value);
            if (value >= field.low && value <= field.high)
                EXPECT_NO_THROW(decodeHeader(raw, limits)) << field.mention << " " << value;
            else
                expectRefused(raw, field.mention, limits);
        }
}

TEST(Header, MemoryLimitCountsNAndR)
{
    RawHeader raw = with(12, 18);
    EXPECT_NO_THROW(decodeHeader(raw, ReadLimits())) << "exactly 256 MiB";
    raw[13] = 9;
    expectRefused(raw, "needs 288 MiB of memory, more than the accepted 256 MiB", ReadLimits());
    raw = with(12, 20);
    raw[13] = 16;
    expectRefused(raw, "needs 2048 MiB", ReadLimits());
}

TEST(Header, MacIsTiedToThePassword)
{
    std::string message;
    EXPECT_EQ(reasonOf([] { KeyedHeader::unlock(knownHeader().raw(), secret("wrong"), testLimits()); }, &message),
              Reason::WrongKey);
    EXPECT_EQ(message, "wrong password or damaged header");
}

TEST(Header, RandomHeadersAreRefused)
{
    std::mt19937 random(7);
    int decoded = 0;
    for (int round = 0; round < 20000; ++round) {
        RawHeader raw = knownHeader().raw();
        if (round % 2 == 0) { // completely random behind the magic
            for (std::size_t i = kMagic.size(); i < raw.size(); ++i)
                raw[i] = static_cast<std::uint8_t>(random());
        } else { // a few random changes
            for (unsigned i = 0, changes = 1 + random() % 3; i < changes; ++i)
                raw[random() % raw.size()] = static_cast<std::uint8_t>(random());
            if (raw == knownHeader().raw())
                continue;
        }
        try {
            const HeaderFields fields = decodeHeader(raw, testLimits());
            ++decoded;
            EXPECT_LE(fields.cost.memory(), testLimits().maxKdfMemory);
            EXPECT_FALSE(headerIsAuthentic(raw, knownHeader().keys().mac));
        } catch (const Failure& failure) {
            EXPECT_EQ(failure.reason(), Reason::Unsupported);
        }
    }
    EXPECT_GT(decoded, 1000) << "the changes should also reach the check of the MAC";
}

} // namespace
} // namespace filelock::test
