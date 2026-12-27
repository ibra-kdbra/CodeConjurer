#include "filelock/legacy.hpp"
#include "support.hpp"

#include <sys/stat.h>

namespace filelock::test {
namespace {

struct Vector {
    const char* typed;
    const char* effective;
    const char* plain;
    const char* container;
};

// Files made by the program that wrote the old format.
const Vector kVectors[] = {
    {"maple syrup 7", "maple", "The kettle is on.\n",
     "f3297f8349ba3cdb86f9c38132000000ea6ca978fb5eaf02469d44f090079080d091bb7f55fc4916e7bfd0ef499814afad88e59e82a14f"
     "c4986d771d316e1ebd82d7"},
    {"Z\xc3\xbcrich-42", "Z\xc3\xbcrich-42", "A",
     "79edf0b66c7c10a0b42c48c121000000e4bb140e2baada0bea330d4438534b902e774e2d6eae13c8dec4c90f7615d651a9"},
    {"pebble", "pebble", "", "70c4ddcbfe62d94e53f340a2200000007897ecc79f794c8bd8adf87345b5da2cf02f5139deb6a14c06f116085660678e"},
    {"", "", "0123456789abcdef0123456789abcdef0",
     "74ba82c941781ee84ab0faa641000000a70079750b2b0004c0732fc57802ef756e3496108d90d403809c33e8f688e47073d75bc1575f66"
     "35fd5c680b72b21266ae63c8def2208dd0439f1623c632d077b7"},
};

Bytes decryptLegacyBytes(const Bytes& container, std::string_view typed)
{
    const TempDir dir;
    writeFile(dir / "f", container);
    InputFile input = InputFile::open(dir / "f");
    LegacyReader reader(input);
    MemorySink sink;
    reader.readContent(legacyPassword(ByteView(typed)).effective, sink);
    EXPECT_EQ(sink.bytes.size(), reader.contentSize());
    return sink.bytes;
}

/// Writer for the tests alone, built on real GCM as the old program was.
Bytes makeLegacy(const Bytes& plain, std::string_view password)
{
    const SecretBytes key = pbkdf2HmacSha3(ByteView(password), ByteView(std::string_view("SodiumChloride")), 4096, 32);
    Sha3 digest;
    digest.add(plain);
    Bytes whole = plain;
    for (const std::uint8_t byte : digest.finish())
        whole.push_back(byte);
    Bytes sealed(whole.size() + Aes256Gcm::kTagSize);
    const Nonce iv{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    Aes256Gcm(Aes256Gcm::Mode::Seal, key, {}).seal(iv, whole, sealed);
    sealed.resize(whole.size()); // the old format has no tag
    Bytes container(iv.begin(), iv.end());
    for (int shift = 0; shift < 32; shift += 8)
        container.push_back(static_cast<std::uint8_t>(whole.size() >> shift));
    container.insert(container.end(), sealed.begin(), sealed.end());
    return container;
}

TEST(Legacy, KnownKeys)
{
    const ByteView salt(std::string_view("SodiumChloride"));
    EXPECT_EQ(toHex(pbkdf2HmacSha3(secret("maple"), salt, 4096, 32)),
              "f7ce30740239f28cc67698eb4a88404cb15c39c2c620ca4202261da2e38d1f59");
    EXPECT_EQ(toHex(pbkdf2HmacSha3(secret(""), salt, 4096, 32)),
              "be9031b38e43d3e76a74412bb82b71109a9ecd42612cba08e3cfcd958c681568");
}

TEST(Legacy, KnownContainers)
{
    for (const Vector& v : kVectors) {
        EXPECT_EQ(textOf(decryptLegacyBytes(fromHex(v.container), v.typed)), v.plain) << v.typed;
        EXPECT_EQ(textOf(decryptLegacyBytes(fromHex(v.container), v.effective)), v.plain) << v.typed;
    }
}

TEST(Legacy, OnlyTheFirstWordOfThePasswordCounts)
{
    using namespace std::string_view_literals;
    const struct {
        std::string_view typed;
        std::string_view effective;
        bool shortened;
    } cases[] = {{"one"sv, "one"sv, false},          {"one two"sv, "one"sv, true},
                 {" \t\v\f\r\none"sv, "one"sv, true}, {"one\ttwo"sv, "one"sv, true},
                 {"one "sv, "one"sv, true},          {""sv, ""sv, false},
                 {"   "sv, ""sv, true},              {"a\0b c"sv, "a\0b"sv, true}};
    for (const auto& c : cases) {
        const LegacyPassword password = legacyPassword(ByteView(c.typed));
        EXPECT_TRUE(sameBytes(password.effective, ByteView(c.effective))) << c.typed;
        EXPECT_EQ(password.shortened, c.shortened) << c.typed;
    }
}

TEST(Legacy, SizesAroundTheBlocksOfTheReader)
{
    for (const std::size_t size : {0u, 1u, 31u, 32u, 33u, 65535u, 65536u, 65537u, 200000u}) {
        const Bytes container = makeLegacy(pattern(size), "pw");
        EXPECT_EQ(container.size(), 48 + size);
        EXPECT_EQ(decryptLegacyBytes(container, "pw"), pattern(size)) << size;
    }
}

TEST(Legacy, WrongPasswordAndAccidentalDamage)
{
    const Bytes container = fromHex(kVectors[0].container);
    EXPECT_EQ(reasonOf([&] { decryptLegacyBytes(container, "mapl"); }), Reason::Damaged);
    for (std::size_t at = 0; at < container.size(); ++at) {
        Bytes damaged = container;
        damaged[at] ^= 1;
        EXPECT_EQ(reasonOf([&] { decryptLegacyBytes(damaged, "maple"); }), Reason::Damaged) << at;
    }
}

TEST(Legacy, LengthMustMatchTheFileExactly)
{
    const Bytes container = fromHex(kVectors[0].container);
    for (std::size_t size = 0; size < container.size(); ++size)
        EXPECT_EQ(reasonOf([&] {
                      decryptLegacyBytes(Bytes(container.begin(), container.begin() + static_cast<std::ptrdiff_t>(size)),
                                         "maple");
                  }),
                  Reason::Damaged)
            << size;
    Bytes longer = container;
    longer.insert(longer.end(), 9, 0);
    EXPECT_EQ(reasonOf([&] { decryptLegacyBytes(longer, "maple"); }), Reason::Damaged);

    // Lengths below that of the digest, negative, and the largest possible one.
    for (const char* length : {"00000000", "1f000000", "ffffffff", "00000080", "ffffff7f"})
        EXPECT_EQ(reasonOf([&] { decryptLegacyBytes(fromHex(std::string("000102030405060708090a0b") + length), "x"); }),
                  Reason::Damaged)
            << length;
    Bytes small = fromHex("000102030405060708090a0b1f000000");
    small.resize(16 + 31);
    EXPECT_EQ(reasonOf([&] { decryptLegacyBytes(small, "x"); }), Reason::Damaged);
}

TEST(Legacy, FileThatGrowsMeanwhile)
{
    const TempDir dir;
    Bytes container = makeLegacy(pattern(100), "x");
    writeFile(dir / "f", container);
    InputFile input = InputFile::open(dir / "f");
    LegacyReader reader(input);
    container.push_back(0);
    writeFile(dir / "f", container);
    MemorySink sink;
    EXPECT_EQ(reasonOf([&] { reader.readContent(ByteView(std::string_view("x")), sink); }), Reason::Damaged);
}

TEST(Legacy, CurrentFormatAndPipesAreRefused)
{
    std::string message;
    const Bytes current = seal(knownHeader(), "n", pattern(10));
    EXPECT_EQ(reasonOf([&] { decryptLegacyBytes(current, "x"); }, &message), Reason::Unsupported);
    EXPECT_NE(message.find("without --legacy"), std::string::npos);

    const TempDir dir;
    ASSERT_EQ(::mkfifo((dir / "pipe").c_str(), 0600), 0);
    InputFile pipe = InputFile::open(dir / "pipe");
    EXPECT_EQ(reasonOf([&] { LegacyReader reader(pipe); }), Reason::System);
}

TEST(Legacy, KnowsItsOwnShape)
{
    LegacyPrefix start{};
    start[12] = 0x32;
    EXPECT_TRUE(looksLegacy(start, 16 + 0x32));
    EXPECT_FALSE(looksLegacy(start, 16 + 0x33));
    start[15] = 0x80; // negative
    EXPECT_FALSE(looksLegacy(start, 16 + std::uint64_t{0x80000032}));
}

} // namespace
} // namespace filelock::test
