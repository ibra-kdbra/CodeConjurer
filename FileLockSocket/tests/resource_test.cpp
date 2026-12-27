// Watches every allocation of this process, in order to prove that a hostile header or length field is refused
// before it costs anything. The key derivation reserves its memory through OpenSSL's allocator, so it shows up here.
#include "filelock/legacy.hpp"
#include "support.hpp"

#include <openssl/crypto.h>

#include <atomic>
#include <cstdlib>
#include <new>

namespace {

std::atomic<std::size_t> largest{0};

void* record(std::size_t size, void* memory)
{
    std::size_t seen = largest.load();
    while (size > seen && !largest.compare_exchange_weak(seen, size)) {
    }
    return memory;
}

void* opensslMalloc(std::size_t size, const char*, int) { return record(size, std::malloc(size)); }
void* opensslRealloc(void* old, std::size_t size, const char*, int) { return record(size, std::realloc(old, size)); }
void opensslFree(void* memory, const char*, int) { std::free(memory); }

} // namespace

// All single-object forms are replaced together, because a sanitizer brings its own version of each. Not inlined,
// because the compiler would otherwise see malloc and delete, or new and free, as pairs that do not belong together.
[[gnu::noinline]] void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    return record(size, std::malloc(size == 0 ? 1 : size));
}
[[gnu::noinline]] void* operator new(std::size_t size)
{
    if (void* memory = operator new(size, std::nothrow))
        return memory;
    throw std::bad_alloc();
}
[[gnu::noinline]] void operator delete(void* memory) noexcept { std::free(memory); }
[[gnu::noinline]] void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
[[gnu::noinline]] void operator delete(void* memory, const std::nothrow_t&) noexcept { std::free(memory); }

namespace filelock::test {
namespace {

constexpr std::size_t kSmall = 256 * 1024;

RawHeader headerWith(std::initializer_list<std::pair<std::size_t, std::uint8_t>> changes)
{
    RawHeader raw = knownHeader().raw();
    raw[12] = 14;
    for (const auto& [at, value] : changes)
        raw[at] = value;
    return raw;
}

TEST(Resources, TheWatchSeesAKeyDerivation)
{
    const RawHeader raw = headerWith({});
    largest = 0;
    EXPECT_EQ(reasonOf([&] { KeyedHeader::unlock(raw, secret("x"), ReadLimits()); }), Reason::WrongKey);
    EXPECT_GE(largest.load(), std::size_t{16} << 20);
}

TEST(Resources, RefusedHeadersCostNothing)
{
    const RawHeader refused[] = {
        headerWith({{0, 'X'}}),           headerWith({{8, 2}}),           headerWith({{9, 2}}),
        headerWith({{10, 2}}),            headerWith({{11, 1}}),          headerWith({{12, 13}}),
        headerWith({{12, 21}}),           headerWith({{12, 63}}),         headerWith({{12, 255}}),
        headerWith({{13, 0}}),            headerWith({{13, 17}}),         headerWith({{13, 255}}),
        headerWith({{14, 0}}),            headerWith({{14, 5}}),          headerWith({{15, 11}}),
        headerWith({{15, 21}}),           headerWith({{15, 63}}),         headerWith({{55, 1}}),
        headerWith({{63, 1}}),            headerWith({{12, 19}}),         headerWith({{12, 20}, {13, 16}, {14, 4}}),
        headerWith({{12, 18}, {13, 9}}),
    };
    const SecretBytes password = secret("x");
    for (const RawHeader& raw : refused) {
        largest = 0;
        EXPECT_EQ(reasonOf([&] { KeyedHeader::unlock(raw, password, ReadLimits()); }), Reason::Unsupported);
        EXPECT_LT(largest.load(), kSmall) << toHex(raw);
    }
}

TEST(Resources, OldFormatDoesNotTrustItsLength)
{
    const TempDir dir;
    writeFile(dir / "f", fromHex("000102030405060708090a0bffffff7f"));
    largest = 0;
    InputFile input = InputFile::open(dir / "f");
    EXPECT_EQ(reasonOf([&] { LegacyReader reader(input); }), Reason::Damaged);
    EXPECT_LT(largest.load(), kSmall);
}

TEST(Resources, BuffersDependOnTheChunkSizeOnly)
{
    struct NullSink : ByteSink {
        void write(ByteView) override {}
    } nowhere;
    const Metadata metadata{"n", pattern(3'000'000).size()};
    MemorySource source(pattern(3'000'000));
    knownHeader();
    largest = 0;
    sealContainer(knownHeader(), metadata, source, nowhere);
    EXPECT_LT(largest.load(), 3u * 4096u);
}

} // namespace
} // namespace filelock::test

int main(int argc, char** argv)
{
    // Has to happen before OpenSSL allocates anything.
    if (CRYPTO_set_mem_functions(opensslMalloc, opensslRealloc, opensslFree) != 1)
        return 1;
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
