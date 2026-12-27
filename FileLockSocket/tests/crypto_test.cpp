// The primitives against published vectors: this checks how OpenSSL is called, not OpenSSL.
#include "filelock/crypto.hpp"
#include "support.hpp"

namespace filelock::test {
namespace {

TEST(Scrypt, Rfc7914Vectors)
{
    EXPECT_EQ(toHex(scrypt(secret(""), secret(""), {4, 1, 1}, 64)),
              "77d6576238657b203b19ca42c18a0497f16b4844e3074ae8dfdffa3fede21442"
              "fcd0069ded0948f8326a753a0fc81f17e8d3e0fb2e0d3628cf35e20c38d18906");
    EXPECT_EQ(toHex(scrypt(secret("password"), secret("NaCl"), {10, 8, 16}, 64)),
              "fdbabe1c9d3472007856e7190d01e9fe7c6ad7cbc8237830e77376634b373162"
              "2eaf30d92e22a3886ff109279d9830dac727afb94a83ee6d8360cbdfa2cc0640");
    EXPECT_EQ(toHex(scrypt(secret("pleaseletmein"), secret("SodiumChloride"), {14, 8, 1}, 64)),
              "7023bdcb3afd7348461c06cd81fd38ebfda8fbba904f8e3ea9b543f6545da1f2"
              "d5432955613f0fcf62d49705242a9af9e61e85dc0d651e40dfcf017b45575887");
}

TEST(Scrypt, WorksForEveryAcceptedShape)
{
    // The memory limit handed to OpenSSL is computed here; if it were too tight, some of these would fail.
    for (const std::uint8_t r : {1, 2, 8, 16})
        for (const std::uint8_t p : {1, 2, 3, 4})
            EXPECT_EQ(scrypt(secret("x"), secret("y"), {4, r, p}, 64).size(), 64u) << int(r) << " " << int(p);
}

TEST(HmacSha256, Rfc4231Vectors)
{
    EXPECT_EQ(toHex(HmacSha256(Bytes(20, 0x0b)).add(bytesOf("Hi There")).finish()),
              "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
    EXPECT_EQ(toHex(HmacSha256(bytesOf("Jefe")).add(bytesOf("what do ya want ")).add(bytesOf("for nothing?")).finish()),
              "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
}

TEST(Aes256Gcm, SpecificationVectorWithAdditionalData)
{
    // Test case 16 of the GCM specification submitted to NIST.
    const Bytes key = fromHex("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308");
    const Bytes plain = fromHex("d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
                                "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39");
    const Bytes extra = fromHex("feedfacedeadbeeffeedfacedeadbeefabaddad2");
    const Nonce nonce{0xca, 0xfe, 0xba, 0xbe, 0xfa, 0xce, 0xdb, 0xad, 0xde, 0xca, 0xf8, 0x88};
    Bytes sealed(plain.size() + Aes256Gcm::kTagSize);
    Aes256Gcm(Aes256Gcm::Mode::Seal, key, extra).seal(nonce, plain, sealed);
    EXPECT_EQ(toHex(sealed), "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa"
                             "8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662"
                             "76fc6ece0f4e1768cddf8853bb2d551b");

    Aes256Gcm opener(Aes256Gcm::Mode::Open, key, extra);
    Bytes opened(plain.size());
    EXPECT_TRUE(opener.open(nonce, sealed, opened));
    EXPECT_EQ(opened, plain);
    sealed.back() ^= 1;
    EXPECT_FALSE(opener.open(nonce, sealed, opened));
    EXPECT_TRUE(allZero(opened)) << "unverified plaintext must not stay in the buffer";
}

TEST(Sha3, EmptyAndAbc)
{
    EXPECT_EQ(toHex(Sha3().finish()), "a7ffc6f8bf1ed76651c14756a061d662f580ff4de43b49fa82d80a4b80f8434a");
    Sha3 abc;
    abc.add(bytesOf("abc"));
    EXPECT_EQ(toHex(abc.finish()), "3a985da74fe225b2045c172d6bd390bd855f086e3e9d525b46bfe24511431532");
}

TEST(SameBytes, ComparesLengthAndContent)
{
    EXPECT_TRUE(sameBytes(bytesOf("abc"), bytesOf("abc")));
    EXPECT_FALSE(sameBytes(bytesOf("abc"), bytesOf("abd")));
    EXPECT_FALSE(sameBytes(bytesOf("abc"), bytesOf("ab")));
    EXPECT_TRUE(sameBytes({}, {}));
}

TEST(FillRandom, DeliversSomethingNewEachTime)
{
    Digest a{};
    Digest b{};
    fillRandom(a);
    fillRandom(b);
    EXPECT_FALSE(allZero(a));
    EXPECT_NE(a, b);
}

TEST(SecretBytes, TruncateWipesAndMovesLeaveNothingBehind)
{
    SecretBytes bytes = secret("swordfish");
    const std::uint8_t* const memory = bytes.data();
    bytes.truncate(5);
    EXPECT_EQ(textOf(Bytes(bytes.data(), bytes.data() + bytes.size())), "sword");
    EXPECT_TRUE(allZero({memory + 5, 4}));

    SecretBytes target = std::move(bytes);
    EXPECT_EQ(target.data(), memory) << "a move must not copy the secret";
    EXPECT_EQ(target.size(), 5u);
    EXPECT_EQ(bytes.size(), 0u);
}

TEST(BigEndian, RoundTrip)
{
    std::array<std::uint8_t, 8> raw{};
    storeBigEndian(0x0102030405060708, raw);
    EXPECT_EQ(toHex(raw), "0102030405060708");
    EXPECT_EQ(loadBigEndian(raw), 0x0102030405060708u);
    EXPECT_EQ(loadBigEndian(ByteView(raw).part(4, 4)), 0x05060708u);
}

} // namespace
} // namespace filelock::test
