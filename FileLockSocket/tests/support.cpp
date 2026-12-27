#include "support.hpp"

#include <openssl/evp.h>
#include <sys/stat.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <stdexcept>

namespace filelock {

std::ostream& operator<<(std::ostream& out, Reason reason)
{
    static const char* const names[] = {"System",  "Usage",   "WrongKey", "Damaged",  "Unsupported",  "TooLarge",
                                        "BadName", "Exists",  "Network",  "TimedOut", "PeerReported", "Interrupted"};
    return out << names[static_cast<int>(reason)];
}

} // namespace filelock

namespace filelock::test {

Bytes fromHex(std::string_view hex)
{
    Bytes bytes;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2)
        bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(i, 2)), nullptr, 16)));
    return bytes;
}

Bytes bytesOf(std::string_view text) { return Bytes(text.begin(), text.end()); }
std::string textOf(const Bytes& bytes) { return std::string(bytes.begin(), bytes.end()); }

Bytes pattern(std::size_t size)
{
    Bytes bytes(size);
    for (std::size_t i = 0; i < size; ++i)
        bytes[i] = static_cast<std::uint8_t>(i % 251);
    return bytes;
}

std::string sha256Hex(ByteView data)
{
    Digest digest{};
    unsigned length = 0;
    if (EVP_Digest(data.data, data.size, digest.data(), &length, EVP_sha256(), nullptr) != 1)
        throw std::runtime_error("SHA-256 failed");
    return toHex(digest);
}

std::size_t MemorySource::read(MutableBytes into)
{
    const std::size_t count = std::min(into.size, data_.size() - position_);
    if (count != 0)
        std::memcpy(into.data, data_.data() + position_, count);
    position_ += count;
    return count;
}

TempDir::TempDir()
{
    std::string name = (std::filesystem::temp_directory_path() / "filelock-test-XXXXXX").string();
    if (::mkdtemp(name.data()) == nullptr)
        throw std::runtime_error("cannot create a temporary directory");
    path_ = name;
}

TempDir::~TempDir()
{
    std::error_code ignored;
    ::chmod(path_.c_str(), 0700);
    std::filesystem::remove_all(path_, ignored);
}

std::set<std::string> TempDir::names() const
{
    std::set<std::string> names;
    for (const auto& entry : std::filesystem::directory_iterator(path_))
        names.insert(entry.path().filename().string());
    return names;
}

void writeFile(const std::string& path, ByteView content)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(content.data), static_cast<std::streamsize>(content.size));
    if (!out.flush())
        throw std::runtime_error("cannot write " + path);
}

Bytes readFile(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("cannot read " + path);
    return Bytes(std::istreambuf_iterator<char>(in), {});
}

bool exists(const std::string& path)
{
    struct stat status{};
    return ::lstat(path.c_str(), &status) == 0;
}

ReadLimits testLimits()
{
    ReadLimits limits;
    limits.minLog2N = 1;
    return limits;
}

WriteSettings testSettings(std::uint8_t chunkLog2)
{
    WriteSettings settings;
    settings.cost.log2N = 10;
    settings.chunkLog2 = chunkLog2;
    return settings;
}

const KeyedHeader& knownHeader()
{
    static const KeyedHeader header = [] {
        HeaderFields fields;
        fields.cost.log2N = 10;
        fields.chunkLog2 = 12;
        for (std::size_t i = 0; i < fields.salt.size(); ++i)
            fields.salt[i] = static_cast<std::uint8_t>(i);
        for (std::size_t i = 0; i < fields.noncePrefix.size(); ++i)
            fields.noncePrefix[i] = static_cast<std::uint8_t>(0xa0 + i);
        return test_access::Factory::withFixedRandomness(secret(kPassword), fields);
    }();
    return header;
}

Bytes seal(const KeyedHeader& header, const std::string& name, const Bytes& content)
{
    MemorySource source(content);
    MemorySink sink;
    sealContainer(header, {name, content.size()}, source, sink);
    return sink.bytes;
}

namespace {

RawHeader headerOf(MemorySource& source)
{
    RawHeader raw{};
    if (source.read(raw) != raw.size())
        throw Failure(Reason::Damaged, "shorter than a header");
    return raw;
}

Opened openRest(const KeyedHeader& header, MemorySource& source, const ReadLimits& limits)
{
    ContainerReader reader(header, limits);
    Opened opened;
    opened.metadata = reader.readMetadata(source);
    MemorySink sink;
    opened.summary = reader.readContent(source, sink);
    opened.content = std::move(sink.bytes);
    return opened;
}

} // namespace

Opened open(const Bytes& container, std::string_view password, const ReadLimits& limits)
{
    MemorySource source(container);
    const RawHeader raw = headerOf(source);
    return openRest(KeyedHeader::unlock(raw, secret(password), limits), source, limits);
}

Opened openWithKnownKeys(const Bytes& container, const ReadLimits& limits)
{
    MemorySource source(container);
    const RawHeader raw = headerOf(source);
    return openRest(test_access::Factory::withKnownKeys(raw, limits, knownHeader().keys()), source, limits);
}

} // namespace filelock::test
