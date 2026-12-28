// Reads the parts of a 64-bit ELF file that the tracer needs: sections, symbols, identification.
#pragma once

#include "binary/cursor.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace calltrace {

struct ElfSection {
    std::string name;
    std::uint32_t type = 0;
    std::uint64_t flags = 0;
    std::uint64_t address = 0;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::uint32_t link = 0;
};

struct ElfSegment {
    std::uint32_t type = 0;
    std::uint32_t flags = 0;
    std::uint64_t offset = 0;
    std::uint64_t address = 0;
    std::uint64_t fileSize = 0;
    std::uint64_t memorySize = 0;
};

struct ElfSymbol {
    std::uint64_t address = 0;
    std::uint64_t size = 0;
    std::string_view name;
    bool isLocal = false;  // only visible in its own file
};

class ElfFile {
public:
    // Both throw FormatError with a text that explains what is wrong with the file.
    // The descriptor is duplicated; the caller keeps its own.
    static std::shared_ptr<ElfFile> fromDescriptor(int descriptor, std::string path);
    static std::shared_ptr<ElfFile> fromBytes(std::vector<std::uint8_t> bytes, std::string path);
    // Throws std::system_error if the file cannot be opened.
    static std::shared_ptr<ElfFile> open(const std::string& path);

    ~ElfFile();
    ElfFile(const ElfFile&) = delete;
    ElfFile& operator=(const ElfFile&) = delete;

    const std::string& path() const { return path_; }
    std::uint16_t machine() const { return machine_; }
    std::uint16_t fileType() const { return fileType_; }
    std::uint64_t entry() const { return entry_; }
    const std::vector<ElfSection>& sections() const { return sections_; }
    const std::vector<ElfSegment>& segments() const { return segments_; }

    const ElfSection* find(std::string_view name) const;
    // Contents of a section, decompressed if necessary. Loaded on first use, valid as long as the file object.
    ByteView contents(const ElfSection& section);
    // Same for a section given by name; also finds the old spelling ".zdebug_*". Empty if there is none.
    ByteView contents(std::string_view name);

    // Function symbols from .symtab, or from .dynsym if there is no .symtab, ordered by address.
    const std::vector<ElfSymbol>& functionSymbols();
    // Address of a defined symbol, looked up in both symbol tables.
    std::optional<std::uint64_t> symbolAddress(std::string_view name);
    std::optional<ElfSymbol> symbolAt(std::uint64_t address);

    // Whether an address belongs to a section with machine code.
    bool isCode(std::uint64_t address) const;

    std::vector<std::uint8_t> buildId();
    struct DebugLink {
        std::string name;
        std::uint32_t crc = 0;
    };
    std::optional<DebugLink> debugLink();
    // File name and build number of a file shared between several debug files.
    std::optional<std::string> alternateDebugLink();
    std::uint32_t crcOfFile();

private:
    ElfFile(int descriptor, std::vector<std::uint8_t> bytes, std::string path);
    void parse();
    std::vector<std::uint8_t> readRange(std::uint64_t offset, std::uint64_t size) const;
    std::vector<std::uint8_t> decompress(ByteView packed, std::uint64_t expected, std::uint32_t method,
                                         const std::string& name) const;
    void collectSymbols(std::string_view tableName, std::vector<ElfSymbol>& out, bool functionsOnly);

    int descriptor_ = -1;
    std::vector<std::uint8_t> bytes_;
    std::uint64_t fileSize_ = 0;
    std::string path_;
    std::uint16_t machine_ = 0;
    std::uint16_t fileType_ = 0;
    std::uint64_t entry_ = 0;
    std::vector<ElfSection> sections_;
    std::vector<ElfSegment> segments_;
    std::map<const ElfSection*, std::vector<std::uint8_t>> loaded_;
    std::optional<std::vector<ElfSymbol>> functions_;
};

}  // namespace calltrace
