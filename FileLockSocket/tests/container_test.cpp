#include "nonce_sequence.hpp"
#include "support.hpp"

#include <functional>
#include <random>

namespace filelock::test {
namespace {

constexpr std::size_t kChunk = 4096; // of knownHeader()
constexpr std::size_t kFirstChunkAt = kHeaderSize + kSealedMetadataSize;
constexpr std::size_t kSealedChunk = kChunk + kTagSize;

const Bytes& teaContainer()
{
    static const Bytes container = seal(knownHeader(), "tea.txt", bytesOf("Two sugars, please.\n"));
    return container;
}

// ---- Known answers -------------------------------------------------------------------------------------------

TEST(KnownAnswer, DerivedKeysAndHeaderMac)
{
    EXPECT_EQ(toHex(knownHeader().keys().encryption),
              "101dc90d042d3c471cbeb54e97f62f98ac209f6203196cbc5580831fc5b012da");
    EXPECT_EQ(toHex(knownHeader().keys().mac), "e9f2b6bf2a64fa2e749a2b67ab449e81006da336453a779b01df0232187adb00");
    EXPECT_EQ(toHex(knownHeader().mac()), "ff0f11ee9001f9f13bebb34ce4694bd5b6784c2ce9296f2fd4cc3ecef6997908");
}

struct KnownContainer {
    const char* name;
    Bytes content;
    std::size_t size;
    const char* sha256;
};

TEST(KnownAnswer, WholeContainers)
{
    const KnownContainer known[] = {
        {"tea.txt", bytesOf("Two sugars, please.\n"), 420,
         "a2ea3ca316089b626cbc6669089e3ac31ee5b94a93dc913626937f18a74ea3d3"},
        {"empty", {}, 400, "b0b7696688b425f1a318496a2d6ee96ad9085b5880d0edb699b38b4760293080"},
        {"chunks.bin", pattern(4096), 4496, "1babb6e9fd18d2313e5eb36e7f9b6719bf60fd2bd0da8e83f487dcb89af212ca"},
        {"chunks2.bin", pattern(4097), 4513, "1a79b7635f1cadddabbefa7076850dcb4198e9836727158aa80584690cb7d147"},
    };
    for (const KnownContainer& k : known) {
        const Bytes container = seal(knownHeader(), k.name, k.content);
        EXPECT_EQ(container.size(), k.size) << k.name;
        EXPECT_EQ(sha256Hex(container), k.sha256) << k.name;
        const Opened opened = open(container);
        EXPECT_EQ(opened.metadata.name, k.name);
        EXPECT_EQ(opened.metadata.size, k.content.size());
        EXPECT_EQ(opened.content, k.content);
    }
    EXPECT_EQ(toHex(ByteView(teaContainer()).part(384, 36)),
              "de1041cdf194267169df45d28ab5d9011d6cd64ae6fa5525339199d5852f1ef5890e471a");
}

// ---- Round trips and sizes -----------------------------------------------------------------------------------

TEST(Container, SizesAroundChunkBoundaries)
{
    for (const std::size_t size : {std::size_t{0}, std::size_t{1}, kChunk - 1, kChunk, kChunk + 1, 3 * kChunk - 1,
                                   3 * kChunk, 3 * kChunk + 1}) {
        const Bytes content = pattern(size);
        const Bytes container = seal(knownHeader(), "n", content);
        EXPECT_EQ(container.size(), containerSize(size, kChunk)) << size;
        EXPECT_EQ(contentSize(container.size(), kChunk), size);
        const Opened opened = openWithKnownKeys(container);
        EXPECT_EQ(opened.content, content) << size;
        EXPECT_EQ(opened.summary.bytes, size);
    }
}

TEST(Container, ContentSizeRejectsImpossibleSizes)
{
    EXPECT_EQ(contentSize(0, kChunk), std::nullopt);
    EXPECT_EQ(contentSize(399, kChunk), std::nullopt);
    EXPECT_EQ(contentSize(400, kChunk), 0u);
    EXPECT_EQ(contentSize(384 + kSealedChunk, kChunk), kChunk);
    for (std::size_t extra = 1; extra <= 16; ++extra) // at most a tag behind a full chunk
        EXPECT_EQ(contentSize(384 + kSealedChunk + extra, kChunk), std::nullopt) << extra;
    EXPECT_EQ(contentSize(384 + kSealedChunk + 17, kChunk), kChunk + 1);
}

TEST(Container, EveryAcceptedChunkSizeWorks)
{
    for (std::uint8_t log2 = 12; log2 <= 20; ++log2) {
        const KeyedHeader header = KeyedHeader::create(secret("p"), testSettings(log2));
        const Bytes content = pattern((std::size_t{1} << log2) + 5);
        EXPECT_EQ(open(seal(header, "n", content), "p").content, content) << int(log2);
    }
}

TEST(Container, SizeIsUnknownOnlyForLongStreams)
{
    // As with a pipe: nobody says in advance how much will come.
    for (const std::size_t size : {std::size_t{0}, std::size_t{7}, kChunk, kChunk + 1, 5 * kChunk}) {
        MemorySource source(pattern(size));
        MemorySink sink;
        sealContainer(knownHeader(), {"", std::nullopt}, source, sink);
        const Opened opened = openWithKnownKeys(sink.bytes);
        EXPECT_EQ(opened.content, pattern(size));
        EXPECT_EQ(opened.metadata.name, "");
        EXPECT_EQ(opened.metadata.size, size <= kChunk ? std::optional<std::uint64_t>(size) : std::nullopt) << size;
    }
}

TEST(Container, NameUpTo255Bytes)
{
    const std::string longest(255, 'n');
    EXPECT_EQ(openWithKnownKeys(seal(knownHeader(), longest, {})).metadata.name, longest);
    EXPECT_EQ(seal(knownHeader(), longest, {}).size(), seal(knownHeader(), "n", {}).size())
        << "the size must not reveal the length of the name";
    EXPECT_EQ(reasonOf([] { seal(knownHeader(), std::string(256, 'n'), {}); }), Reason::Usage);
}

TEST(Container, SameInputNeverGivesTheSameContainer)
{
    const Bytes content = pattern(100);
    const Bytes a = seal(KeyedHeader::create(secret("p"), testSettings()), "n", content);
    const Bytes b = seal(KeyedHeader::create(secret("p"), testSettings()), "n", content);
    ASSERT_EQ(a.size(), b.size());
    const auto part = [](const Bytes& c, std::size_t at, std::size_t size) {
        return Bytes(c.begin() + static_cast<std::ptrdiff_t>(at), c.begin() + static_cast<std::ptrdiff_t>(at + size));
    };
    EXPECT_NE(part(a, 16, 32), part(b, 16, 32)) << "salt";
    EXPECT_NE(part(a, 48, 7), part(b, 48, 7)) << "nonce prefix";
    EXPECT_NE(part(a, 64, 32), part(b, 64, 32)) << "header MAC";
    std::size_t equal = 0; // by chance about one byte in 256 is the same
    for (std::size_t i = kHeaderSize; i < a.size(); ++i)
        equal += a[i] == b[i];
    EXPECT_LT(equal, 20u);
}

TEST(Container, SourceThatDeliversAnotherAmountIsRefusedBeforeTheLastChunk)
{
    for (const std::size_t declared : {std::size_t{0}, std::size_t{99}, std::size_t{101}, kChunk, 3 * kChunk}) {
        MemorySource source(pattern(100));
        MemorySink sink;
        EXPECT_EQ(reasonOf([&] { sealContainer(knownHeader(), {"n", declared}, source, sink); }), Reason::System);
        EXPECT_LE(sink.bytes.size(), kFirstChunkAt) << declared;
    }
    // Growing without end must be noticed as soon as it is certain, not at the end of the data.
    EndlessSource endless;
    MemorySink sink;
    EXPECT_EQ(reasonOf([&] { sealContainer(knownHeader(), {"n", 2 * kChunk}, endless, sink); }), Reason::System);
    EXPECT_EQ(sink.bytes.size(), kFirstChunkAt + kSealedChunk);
}

TEST(Container, NonceCounterNeverWraps)
{
    NonceSequence nonces(knownHeader().fields().noncePrefix, 0xffffffff);
    EXPECT_EQ(toHex(nonces.next(PartKind::LastChunk)), "a0a1a2a3a4a5a6ffffffff01");
    EXPECT_EQ(reasonOf([&] { nonces.next(PartKind::Chunk); }), Reason::TooLarge);
    EXPECT_EQ(reasonOf([&] { nonces.next(PartKind::Chunk); }), Reason::TooLarge) << "and it stays that way";

    MemorySource source({});
    MemorySink sink;
    const std::uint64_t tooLarge = (std::uint64_t{1} << 32) * kChunk + 1;
    EXPECT_EQ(reasonOf([&] { sealContainer(knownHeader(), {"n", tooLarge}, source, sink); }), Reason::TooLarge);
    EXPECT_TRUE(sink.bytes.empty());
}

TEST(Container, WriterRefusesImpossibleSettings)
{
    WriteSettings settings = testSettings();
    settings.cost.log2N = 64;
    EXPECT_EQ(reasonOf([&] { KeyedHeader::create(secret("p"), settings); }), Reason::Unsupported);
    settings = testSettings();
    settings.chunkLog2 = 40;
    EXPECT_EQ(reasonOf([&] { KeyedHeader::create(secret("p"), settings); }), Reason::Unsupported);
}

// ---- Damage --------------------------------------------------------------------------------------------------

/// What a program does with a container: the output file exists only in the end.
void decryptInto(const TempDir& dir, const Bytes& container, bool deriveKey)
{
    MemorySource source(container);
    RawHeader raw{};
    if (source.read(raw) != raw.size())
        throw Failure(Reason::Damaged, "short");
    const ReadLimits limits = testLimits();
    const KeyedHeader header = deriveKey
                                   ? KeyedHeader::unlock(raw, secret(kPassword), limits)
                                   : test_access::Factory::withKnownKeys(raw, limits, knownHeader().keys());
    ContainerReader reader(header, limits);
    reader.readMetadata(source);
    PendingFile file = OutputDirectory::open(dir.path()).createPending();
    reader.readContent(source, file);
    file.commit("out", false);
}

TEST(Damage, EverySingleBitOfTheHeader)
{
    const TempDir dir;
    for (std::size_t at = 0; at < kHeaderSize; ++at)
        for (int bit = 0; bit < 8; ++bit) {
            Bytes container = teaContainer();
            container[at] ^= static_cast<std::uint8_t>(1 << bit);
            const Reason reason = reasonOf([&] { decryptInto(dir, container, true); });
            EXPECT_TRUE(reason == Reason::WrongKey || reason == Reason::Unsupported) << at << " bit " << bit;
        }
    EXPECT_TRUE(dir.names().empty());
}

TEST(Damage, EveryOtherValueOfEveryByte)
{
    const TempDir dir;
    for (std::size_t at = 0; at < teaContainer().size(); ++at) {
        Bytes container = teaContainer();
        const std::uint8_t right = container[at];
        for (int value = 0; value < 256; ++value) {
            if (value == right)
                continue;
            container[at] = static_cast<std::uint8_t>(value);
            // The keys are fixed here. With the password, a changed salt would lead to other keys on top.
            const Reason reason = reasonOf([&] { openWithKnownKeys(container); });
            ASSERT_TRUE(at < kHeaderSize ? reason == Reason::WrongKey || reason == Reason::Unsupported
                                         : reason == Reason::Damaged)
                << "byte " << at << " value " << value << " gave " << reason;
        }
        EXPECT_EQ(reasonOf([&] { decryptInto(dir, container, false); }),
                  at >= kHeaderSize ? Reason::Damaged : at < 16 || (at >= 55 && at < 64) ? Reason::Unsupported
                                                                                         : Reason::WrongKey)
            << at;
    }
    EXPECT_TRUE(dir.names().empty());
}

TEST(Damage, MetadataOfAnEmptyFile)
{
    // Nothing follows that could contradict it, so it has to be refused on its own.
    const Bytes container = seal(knownHeader(), "empty", {});
    for (std::size_t at = kHeaderSize; at < kFirstChunkAt; ++at) {
        Bytes damaged = container;
        damaged[at] ^= 1;
        std::string message;
        EXPECT_EQ(reasonOf([&] { openWithKnownKeys(damaged); }, &message), Reason::Damaged) << at;
        EXPECT_EQ(message, "the metadata was damaged or modified") << at;
    }
}

TEST(Damage, CutOffAtEveryLength)
{
    const TempDir dir;
    for (std::size_t size = 0; size < teaContainer().size(); ++size) {
        const Bytes cut(teaContainer().begin(), teaContainer().begin() + static_cast<std::ptrdiff_t>(size));
        EXPECT_EQ(reasonOf([&] { decryptInto(dir, cut, false); }), Reason::Damaged) << size;
    }
    const Bytes two = seal(knownHeader(), "n", pattern(kChunk + 3));
    for (std::size_t size = kFirstChunkAt; size < two.size(); ++size) {
        const Bytes cut(two.begin(), two.begin() + static_cast<std::ptrdiff_t>(size));
        EXPECT_EQ(reasonOf([&] { openWithKnownKeys(cut); }), Reason::Damaged) << size;
    }
    EXPECT_TRUE(dir.names().empty());
}

TEST(Damage, AnythingBehindTheEnd)
{
    for (const std::size_t size : {std::size_t{0}, std::size_t{20}, kChunk, kChunk + 1}) {
        const Bytes container = seal(knownHeader(), "n", pattern(size));
        Bytes longer = container;
        longer.push_back(0);
        EXPECT_EQ(reasonOf([&] { openWithKnownKeys(longer); }), Reason::Damaged) << size;
        Bytes twice = container;
        twice.insert(twice.end(), container.begin(), container.end());
        EXPECT_EQ(reasonOf([&] { openWithKnownKeys(twice); }), Reason::Damaged) << size;
    }
}

/// A container of `content`; if not `declared`, one that does not say how long it is, as after reading a pipe.
Bytes sealAs(bool declared, const KeyedHeader& header, const Bytes& content)
{
    MemorySource source(content);
    MemorySink sink;
    sealContainer(header, {"n", declared ? std::optional<std::uint64_t>(content.size()) : std::nullopt}, source, sink);
    return sink.bytes;
}

class ChunksRearranged : public testing::TestWithParam<bool> {};

TEST_P(ChunksRearranged, IsRefused)
{
    // Without a declared size, only the mark of the last chunk tells that nothing is missing.
    const bool declared = GetParam();
    const std::size_t size = 3 * kChunk; // three chunks of the same length, so that only the order can tell
    const Bytes container = sealAs(declared, knownHeader(), pattern(size));
    const auto from = [](const Bytes& bytes, std::size_t begin, std::size_t end) {
        return Bytes(bytes.begin() + static_cast<std::ptrdiff_t>(begin), bytes.begin() + static_cast<std::ptrdiff_t>(end));
    };
    const Bytes head = from(container, 0, kFirstChunkAt);
    Bytes chunk[3];
    for (std::size_t i = 0; i < 3; ++i)
        chunk[i] = from(container, kFirstChunkAt + i * kSealedChunk, kFirstChunkAt + (i + 1) * kSealedChunk);
    const auto assemble = [&](std::initializer_list<Bytes> parts) {
        Bytes all = head;
        for (const Bytes& part : parts)
            all.insert(all.end(), part.begin(), part.end());
        return all;
    };
    const Opened whole = openWithKnownKeys(assemble({chunk[0], chunk[1], chunk[2]}));
    ASSERT_EQ(whole.content.size(), size);
    ASSERT_EQ(whole.metadata.size.has_value(), declared);

    // The last chunk of another container that shares key and nonce prefix, which only a test can make.
    Bytes other = pattern(size);
    other.back() ^= 1;
    const Bytes otherContainer = sealAs(declared, knownHeader(), other);
    const Bytes foreignLast = from(otherContainer, kFirstChunkAt + 2 * kSealedChunk, otherContainer.size());
    ASSERT_EQ(openWithKnownKeys(assemble({chunk[0], chunk[1], foreignLast})).content, other);
    // ... of one with the same key, but a nonce prefix of its own ...
    HeaderFields fields = knownHeader().fields();
    fields.noncePrefix[0] ^= 1;
    const KeyedHeader sibling = test_access::Factory::withFixedRandomness(secret(kPassword), fields);
    ASSERT_TRUE(sameBytes(sibling.keys().encryption, knownHeader().keys().encryption));
    const Bytes sameKey = sealAs(declared, sibling, pattern(size));
    const Bytes sameKeyLast = from(sameKey, kFirstChunkAt + 2 * kSealedChunk, sameKey.size());
    // ... and of one with the same password only.
    const Bytes unrelated = sealAs(declared, KeyedHeader::create(secret(kPassword), testSettings()), pattern(size));
    const Bytes unrelatedLast = from(unrelated, kFirstChunkAt + 2 * kSealedChunk, unrelated.size());

    const std::pair<const char*, Bytes> cases[] = {
        {"first two swapped", assemble({chunk[1], chunk[0], chunk[2]})},
        {"middle moved to the end", assemble({chunk[0], chunk[2], chunk[1]})},
        {"first repeated", assemble({chunk[0], chunk[0], chunk[1], chunk[2]})},
        {"repeated in place of the second", assemble({chunk[0], chunk[0], chunk[2]})},
        {"last repeated", assemble({chunk[0], chunk[1], chunk[2], chunk[2]})},
        {"first removed", assemble({chunk[1], chunk[2]})},
        {"middle removed", assemble({chunk[0], chunk[2]})},
        {"last removed", assemble({chunk[0], chunk[1]})},
        {"last two removed", assemble({chunk[0]})},
        {"all removed", assemble({})},
        {"last of a container with the same key", assemble({chunk[0], chunk[1], sameKeyLast})},
        {"last of a container with the same password", assemble({chunk[0], chunk[1], unrelatedLast})},
    };
    for (const auto& [name, bytes] : cases)
        EXPECT_EQ(reasonOf([&, &bytes = bytes] { openWithKnownKeys(bytes); }), Reason::Damaged) << name;
}

INSTANTIATE_TEST_SUITE_P(Damage, ChunksRearranged, testing::Bool(), [](const testing::TestParamInfo<bool>& info) {
    return info.param ? "SizeDeclared" : "SizeUnknown";
});

TEST(Damage, HeaderOfAnotherContainer)
{
    const KeyedHeader other = KeyedHeader::create(secret(kPassword), testSettings());
    Bytes mixed = teaContainer();
    std::copy(other.raw().begin(), other.raw().end(), mixed.begin());
    EXPECT_EQ(reasonOf([&] { open(mixed); }), Reason::Damaged);
}

// ---- Parts that carry a right tag but break the rules --------------------------------------------------------

/// Seals arbitrary parts with the known key, as a faulty or hostile writer that knows the password could.
Bytes sealParts(const Bytes& metadata, const std::vector<std::pair<Bytes, PartKind>>& chunks)
{
    const KeyedHeader& header = knownHeader();
    Aes256Gcm cipher(Aes256Gcm::Mode::Seal, header.keys().encryption, header.raw());
    Bytes container(header.raw().begin(), header.raw().end());
    const auto put = [&](const Bytes& plain, std::uint32_t counter, PartKind kind) {
        Bytes sealed(plain.size() + kTagSize);
        cipher.seal(makeNonce(header.fields().noncePrefix, counter, kind), plain, sealed);
        container.insert(container.end(), sealed.begin(), sealed.end());
    };
    put(metadata, 0, PartKind::Metadata);
    std::uint32_t counter = 0;
    for (const auto& [plain, kind] : chunks)
        put(plain, counter++, kind);
    return container;
}

Bytes metadataBytes(std::uint64_t size)
{
    Bytes metadata(kMetadataSize);
    metadata[0] = 1;
    metadata[1] = 'n';
    storeBigEndian(size, MutableBytes(metadata).part(256, 8));
    return metadata;
}

constexpr std::uint64_t kUnknown = ~std::uint64_t{0};

TEST(Rules, EmptyLastChunkOnlyInAnEmptyFile)
{
    EXPECT_TRUE(openWithKnownKeys(sealParts(metadataBytes(kUnknown), {{{}, PartKind::LastChunk}})).content.empty());
    EXPECT_EQ(reasonOf([] {
                  openWithKnownKeys(sealParts(metadataBytes(kUnknown),
                                              {{pattern(kChunk), PartKind::Chunk}, {{}, PartKind::LastChunk}}));
              }),
              Reason::Damaged);
}

TEST(Rules, DeclaredSizeMustBeTrue)
{
    for (const std::uint64_t declared : {std::uint64_t{0}, std::uint64_t{9}, std::uint64_t{11}, std::uint64_t{1} << 40})
        EXPECT_EQ(reasonOf([&] {
                      openWithKnownKeys(sealParts(metadataBytes(declared), {{pattern(10), PartKind::LastChunk}}));
                  }),
                  Reason::Damaged)
            << declared;
    // More chunks than declared are refused before the surplus is handed out.
    const Bytes tooMany = sealParts(metadataBytes(kChunk), {{pattern(kChunk), PartKind::Chunk},
                                                             {pattern(kChunk), PartKind::Chunk},
                                                             {pattern(1), PartKind::LastChunk}});
    MemorySource source(Bytes(tooMany.begin() + kHeaderSize, tooMany.end()));
    ContainerReader reader(knownHeader(), testLimits());
    reader.readMetadata(source);
    MemorySink sink;
    EXPECT_EQ(reasonOf([&] { reader.readContent(source, sink); }), Reason::Damaged);
    EXPECT_TRUE(sink.bytes.empty());
}

TEST(Rules, MetadataPaddingMustBeZero)
{
    for (const std::size_t at : {2u, 100u, 255u, 264u, 271u}) {
        Bytes metadata = metadataBytes(kUnknown);
        metadata[at] = 1;
        EXPECT_EQ(reasonOf([&] { openWithKnownKeys(sealParts(metadata, {{{}, PartKind::LastChunk}})); }),
                  Reason::Damaged)
            << at;
    }
}

TEST(Rules, SizeLimitForDeclaredAndRealSize)
{
    ReadLimits limits = testLimits();
    limits.maxContent = kChunk + 1;
    EXPECT_EQ(openWithKnownKeys(seal(knownHeader(), "n", pattern(kChunk + 1)), limits).content.size(), kChunk + 1);
    EXPECT_EQ(reasonOf([&] { openWithKnownKeys(seal(knownHeader(), "n", pattern(kChunk + 2)), limits); }),
              Reason::TooLarge);

    const Bytes undeclared = sealParts(metadataBytes(kUnknown), {{pattern(kChunk), PartKind::Chunk},
                                                                  {pattern(2), PartKind::LastChunk}});
    MemorySource source(Bytes(undeclared.begin() + kHeaderSize, undeclared.end()));
    ContainerReader reader(knownHeader(), limits);
    reader.readMetadata(source);
    MemorySink sink;
    EXPECT_EQ(reasonOf([&] { reader.readContent(source, sink); }), Reason::TooLarge);
    EXPECT_EQ(sink.bytes.size(), kChunk) << "nothing beyond the limit may be handed out";
}

// ---- Passwords -----------------------------------------------------------------------------------------------

TEST(Password, EveryByteCounts)
{
    using namespace std::string_view_literals;
    const Bytes container = seal(KeyedHeader::create(secret("correct horse battery"), testSettings()), "n", pattern(9));
    EXPECT_EQ(open(container, "correct horse battery").content, pattern(9));
    for (const std::string_view wrong : {"correct"sv, "correct horse battery "sv, " correct horse battery"sv,
                                         "Correct horse battery"sv, "correct horse battery\r"sv, ""sv})
        EXPECT_EQ(reasonOf([&] { open(container, wrong); }), Reason::WrongKey) << wrong;

    const Bytes withZero = seal(KeyedHeader::create(secret("a\0b"sv), testSettings()), "n", {});
    EXPECT_NO_THROW(open(withZero, "a\0b"sv));
    EXPECT_EQ(reasonOf([&] { open(withZero, "a"sv); }), Reason::WrongKey);
}

TEST(Password, ZeroBytesAtTheEndDoNotCount)
{
    // Not a wish but a property of scrypt: its first step is HMAC, which fills up short keys with zero bytes.
    using namespace std::string_view_literals;
    const Bytes container = seal(KeyedHeader::create(secret("abc"), testSettings()), "n", pattern(9));
    EXPECT_NO_THROW(open(container, "abc\0"sv));
    EXPECT_EQ(reasonOf([&] { open(container, "abc\0d"sv); }), Reason::WrongKey);
}

// ---- Random damage -------------------------------------------------------------------------------------------

TEST(Fuzz, MutatedContainersNeverOpen)
{
    const Bytes original = seal(knownHeader(), "n", pattern(2 * kChunk + 100));
    std::mt19937 random(20240601);
    const auto below = [&](std::size_t n) { return static_cast<std::size_t>(random() % n); };
    for (int round = 0; round < 12000; ++round) {
        Bytes mutated = original;
        for (std::size_t i = 0, changes = 1 + below(4); i < changes; ++i) {
            const auto at = static_cast<std::ptrdiff_t>(below(mutated.size()));
            switch (below(4)) {
            case 0: mutated[static_cast<std::size_t>(at)] ^= static_cast<std::uint8_t>(1 + below(255)); break;
            case 1: mutated.erase(mutated.begin() + at, mutated.begin() + at + 1); break;
            case 2: mutated.insert(mutated.begin() + at, static_cast<std::uint8_t>(random())); break;
            case 3: mutated.resize(static_cast<std::size_t>(at) + 1); break;
            }
        }
        if (mutated == original)
            continue;
        const Reason reason = reasonOf([&] { openWithKnownKeys(mutated); });
        ASSERT_TRUE(reason == Reason::Damaged || reason == Reason::WrongKey || reason == Reason::Unsupported) << round;
    }
}

} // namespace
} // namespace filelock::test
