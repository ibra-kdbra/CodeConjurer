// Shared by all tests: buffers as sources and sinks, temporary directories, and the fixed values of the
// known-answer tests.
#pragma once

#include "filelock/container.hpp"
#include "filelock/failure.hpp"
#include "filelock/files.hpp"
#include "test_access.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace filelock::test {

using Bytes = std::vector<std::uint8_t>;

Bytes fromHex(std::string_view hex);
Bytes bytesOf(std::string_view text);
std::string textOf(const Bytes& bytes);
Bytes pattern(std::size_t size); // byte i = i mod 251
std::string sha256Hex(ByteView data);

class MemorySource : public ByteSource {
public:
    explicit MemorySource(Bytes data) : data_(std::move(data)) {}
    std::size_t read(MutableBytes into) override;

private:
    Bytes data_;
    std::size_t position_ = 0;
};

class MemorySink : public ByteSink {
public:
    void write(ByteView data) override { bytes.insert(bytes.end(), data.data, data.data + data.size); }
    Bytes bytes;
};

/// Delivers far more than fits into any buffer on the way, so that a sender finishes only if nobody stops it. It does
/// end after 512 MiB, because a test that fails should not fill the disk.
class EndlessSource : public ByteSource {
public:
    std::size_t read(MutableBytes into) override
    {
        const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(into.size, left_));
        std::fill_n(into.data, count, std::uint8_t{0x5a});
        left_ -= count;
        return count;
    }

private:
    std::uint64_t left_ = std::uint64_t{512} << 20;
};

class TempDir {
public:
    TempDir();
    ~TempDir();
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    const std::string& path() const { return path_; }
    std::string operator/(const std::string& name) const { return path_ + "/" + name; }
    std::set<std::string> names() const; // everything in the directory, hidden files included

private:
    std::string path_;
};

void writeFile(const std::string& path, ByteView content);
Bytes readFile(const std::string& path);
bool exists(const std::string& path); // the entry itself, not what a link leads to

inline constexpr std::string_view kPassword = "gr\xc3\xbcner Tee 42";
inline SecretBytes secret(std::string_view text) { return SecretBytes(ByteView(text)); }

/// Accepts cheap key derivations, which the program does not.
ReadLimits testLimits();
WriteSettings testSettings(std::uint8_t chunkLog2 = 12);

/// The header of the known answers: salt 00 01 ... 1F, prefix A0 ... A6, N = 2^10. Derived once and shared.
const KeyedHeader& knownHeader();

Bytes seal(const KeyedHeader& header, const std::string& name, const Bytes& content);

struct Opened {
    Metadata metadata;
    Bytes content;
    ContentSummary summary;
};
/// The complete way of a reader, with key derivation.
Opened open(const Bytes& container, std::string_view password = kPassword, const ReadLimits& limits = testLimits());
/// The same for containers that carry the known header, without spending time on the key again.
Opened openWithKnownKeys(const Bytes& container, const ReadLimits& limits = testLimits());

/// Reason of the Failure that `action` throws. Fails the test if there is none.
template <class Action>
Reason reasonOf(Action&& action, std::string* message = nullptr)
{
    try {
        action();
    } catch (const Failure& failure) {
        if (message != nullptr)
            *message = failure.what();
        return failure.reason();
    }
    ADD_FAILURE() << "expected a Failure, but everything went well";
    return Reason::Interrupted;
}

} // namespace filelock::test

namespace filelock {
std::ostream& operator<<(std::ostream& out, Reason reason); // for readable test output
}
