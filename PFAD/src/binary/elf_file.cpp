#include "binary/elf_file.h"

#include <algorithm>
#include <cerrno>
#include <elf.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

#include <zlib.h>
#ifdef CALLTRACE_HAVE_ZSTD
#include <zstd.h>
#endif

namespace calltrace {

namespace {

constexpr std::uint32_t compressionZlib = 1;
constexpr std::uint32_t compressionZstd = 2;

// No section with a meaning for this program has such a long name.
constexpr std::uint64_t longestSectionName = 256;
// Real notes are much smaller. Many sections can claim the same large part of a damaged file.
constexpr std::uint64_t mostNoteBytes = std::uint64_t{16} << 20;

std::string_view textAt(ByteView table, std::uint64_t offset, std::uint64_t longest = ~std::uint64_t{0}) {
    if (offset >= table.size) return {};
    const char* start = reinterpret_cast<const char*>(table.data) + offset;
    return {start, strnlen(start, std::min<std::uint64_t>(table.size - offset, longest))};
}

const char* machineName(std::uint16_t machine) {
    switch (machine) {
        case EM_386: return "i386";
        case EM_ARM: return "arm";
        case EM_AARCH64: return "aarch64";
        case EM_RISCV: return "riscv";
        case EM_PPC64: return "ppc64";
        case EM_S390: return "s390";
        default: return nullptr;
    }
}

}  // namespace

std::shared_ptr<ElfFile> ElfFile::fromDescriptor(int descriptor, std::string path) {
    const int copy = fcntl(descriptor, F_DUPFD_CLOEXEC, 0);
    if (copy < 0) throw std::system_error(errno, std::generic_category());
    std::shared_ptr<ElfFile> file(new ElfFile(copy, {}, std::move(path)));
    file->parse();
    return file;
}

std::shared_ptr<ElfFile> ElfFile::fromBytes(std::vector<std::uint8_t> bytes, std::string path) {
    std::shared_ptr<ElfFile> file(new ElfFile(-1, std::move(bytes), std::move(path)));
    file->parse();
    return file;
}

std::shared_ptr<ElfFile> ElfFile::open(const std::string& path) {
    const int descriptor = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (descriptor < 0) throw std::system_error(errno, std::generic_category());
    std::shared_ptr<ElfFile> file(new ElfFile(descriptor, {}, path));
    file->parse();
    return file;
}

ElfFile::ElfFile(int descriptor, std::vector<std::uint8_t> bytes, std::string path)
    : descriptor_(descriptor), bytes_(std::move(bytes)), fileSize_(bytes_.size()), path_(std::move(path)) {}

ElfFile::~ElfFile() {
    if (descriptor_ >= 0) ::close(descriptor_);
}

std::vector<std::uint8_t> ElfFile::readRange(std::uint64_t offset, std::uint64_t size) const {
    if (offset > fileSize_ || size > fileSize_ - offset)
        throw FormatError("the file is damaged or cut off (a part of " + std::to_string(size) + " bytes at offset " +
                          std::to_string(offset) + " lies behind its end)");
    if (descriptor_ < 0)
        return {bytes_.begin() + static_cast<std::ptrdiff_t>(offset),
                bytes_.begin() + static_cast<std::ptrdiff_t>(offset + size)};
    std::vector<std::uint8_t> out(size);
    std::size_t done = 0;
    while (done < out.size()) {
        const ssize_t count =
            pread(descriptor_, out.data() + done, out.size() - done, static_cast<off_t>(offset + done));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) throw FormatError(std::string("reading failed: ") + strerror(errno));
        if (count == 0) throw FormatError("the file became shorter while it was read");
        done += static_cast<std::size_t>(count);
    }
    return out;
}

void ElfFile::parse() {
    if (descriptor_ >= 0) {
        struct stat info {};
        if (fstat(descriptor_, &info) != 0) throw FormatError(strerror(errno));
        if (S_ISDIR(info.st_mode)) throw FormatError("Is a directory");
        if (!S_ISREG(info.st_mode)) throw FormatError("not a regular file");
        fileSize_ = static_cast<std::uint64_t>(info.st_size);
    }
    if (fileSize_ == 0) throw FormatError("the file is empty");

    const auto start = readRange(0, std::min<std::uint64_t>(fileSize_, sizeof(Elf64_Ehdr)));
    if (start.size() >= 2 && start[0] == '#' && start[1] == '!')
        throw FormatError("this is a script, not a compiled program; trace its interpreter instead");
    if (start.size() < SELFMAG || std::memcmp(start.data(), ELFMAG, SELFMAG) != 0)
        throw FormatError("not an ELF program");
    if (start.size() > EI_CLASS && start[EI_CLASS] == ELFCLASS32)
        throw FormatError("32-bit programs are not supported");
    if (start.size() < sizeof(Elf64_Ehdr)) throw FormatError("the file is damaged or cut off (no complete ELF header)");
    if (start[EI_CLASS] != ELFCLASS64) throw FormatError("the file is damaged (unknown ELF class)");
    if (start[EI_DATA] != ELFDATA2LSB) throw FormatError("programs with big-endian numbers are not supported");

    Elf64_Ehdr header;
    std::memcpy(&header, start.data(), sizeof(header));
    machine_ = header.e_machine;
    fileType_ = header.e_type;
    entry_ = header.e_entry;
    if (machine_ != EM_X86_64) {
        const char* name = machineName(machine_);
        throw FormatError("programs for another processor (" +
                          (name ? std::string(name) : "number " + std::to_string(machine_)) + ") are not supported");
    }

    std::uint64_t sectionCount = header.e_shnum;
    std::uint64_t nameIndex = header.e_shstrndx;
    if (header.e_shoff != 0) {
        if (header.e_shentsize != sizeof(Elf64_Shdr))
            throw FormatError("the file is damaged (wrong size of the section headers)");
        // With 65280 sections or more the numbers are stored in the first section header.
        if (sectionCount == 0 || nameIndex == SHN_XINDEX) {
            const auto first = readRange(header.e_shoff, sizeof(Elf64_Shdr));
            Elf64_Shdr zero;
            std::memcpy(&zero, first.data(), sizeof(zero));
            if (sectionCount == 0) sectionCount = zero.sh_size;
            if (nameIndex == SHN_XINDEX) nameIndex = zero.sh_link;
        }
        if (sectionCount > fileSize_ / sizeof(Elf64_Shdr))
            throw FormatError("the file is damaged (too many sections)");
        const auto table = readRange(header.e_shoff, sectionCount * sizeof(Elf64_Shdr));
        std::vector<Elf64_Shdr> raw(sectionCount);
        if (!table.empty()) std::memcpy(raw.data(), table.data(), table.size());
        std::vector<std::uint8_t> names;
        if (nameIndex < raw.size() && raw[nameIndex].sh_type != SHT_NOBITS)
            names = readRange(raw[nameIndex].sh_offset, raw[nameIndex].sh_size);
        sections_.reserve(raw.size());
        for (const Elf64_Shdr& entry : raw) {
            ElfSection section;
            section.name = std::string(textAt({names.data(), names.size()}, entry.sh_name, longestSectionName));
            section.type = entry.sh_type;
            section.flags = entry.sh_flags;
            section.address = entry.sh_addr;
            section.offset = entry.sh_offset;
            section.size = entry.sh_size;
            section.link = entry.sh_link;
            sections_.push_back(std::move(section));
        }
    }

    if (header.e_phoff != 0 && header.e_phnum != 0 && header.e_phentsize == sizeof(Elf64_Phdr)) {
        const auto table = readRange(header.e_phoff, std::uint64_t{header.e_phnum} * sizeof(Elf64_Phdr));
        for (std::size_t i = 0; i < header.e_phnum; ++i) {
            Elf64_Phdr entry;
            std::memcpy(&entry, table.data() + i * sizeof(entry), sizeof(entry));
            segments_.push_back({entry.p_type, entry.p_flags, entry.p_offset, entry.p_vaddr, entry.p_filesz,
                                 entry.p_memsz});
        }
    }
}

const ElfSection* ElfFile::find(std::string_view name) const {
    for (const ElfSection& section : sections_)
        if (section.name == name) return &section;
    return nullptr;
}

std::vector<std::uint8_t> ElfFile::decompress(ByteView packed, std::uint64_t expected, std::uint32_t method,
                                              const std::string& name) const {
    // Real debug information shrinks by a factor of 2 to 10. A damaged size must not lead to a huge allocation.
    const std::uint64_t limit = (std::uint64_t{64} << 20) + std::uint64_t{100} * packed.size;
    if (expected > limit) throw FormatError("the file is damaged (section " + name + " claims an impossible size)");
    std::vector<std::uint8_t> out;
    if (method == compressionZlib) {
        z_stream stream{};
        if (inflateInit(&stream) != Z_OK) throw FormatError("zlib cannot be used");
        int state = Z_OK;
        std::size_t consumed = 0;
        while (state == Z_OK && out.size() < expected) {
            const std::size_t before = out.size();
            out.resize(static_cast<std::size_t>(std::min<std::uint64_t>(expected, before + (std::size_t{4} << 20))));
            const std::size_t space = out.size() - before;
            const std::size_t input = std::min<std::size_t>(packed.size - consumed, std::size_t{1} << 30);
            stream.next_in = const_cast<Bytef*>(packed.data + consumed);
            stream.avail_in = static_cast<uInt>(input);
            stream.next_out = out.data() + before;
            stream.avail_out = static_cast<uInt>(space);
            state = inflate(&stream, Z_NO_FLUSH);
            consumed += input - stream.avail_in;
            out.resize(out.size() - stream.avail_out);
            if (out.size() == before && state != Z_STREAM_END) break;
        }
        inflateEnd(&stream);
        if (out.size() != expected) throw FormatError("the file is damaged (section " + name + " cannot be unpacked)");
        return out;
    }
#ifdef CALLTRACE_HAVE_ZSTD
    if (method == compressionZstd) {
        out.resize(expected);
        const std::size_t count = ZSTD_decompress(out.data(), out.size(), packed.data, packed.size);
        if (ZSTD_isError(count) || count != expected)
            throw FormatError("the file is damaged (section " + name + " cannot be unpacked)");
        return out;
    }
#else
    if (method == compressionZstd)
        throw FormatError("section " + name + " is compressed with zstd, which this build does not support");
#endif
    throw FormatError("section " + name + " is compressed with an unknown method (" + std::to_string(method) + ")");
}

ByteView ElfFile::contents(const ElfSection& section) {
    const auto known = loaded_.find(&section);
    if (known != loaded_.end()) return {known->second.data(), known->second.size()};
    if (section.type == SHT_NOBITS || section.type == SHT_NULL) return {};
    std::vector<std::uint8_t> data = readRange(section.offset, section.size);
    if (section.flags & SHF_COMPRESSED) {
        Elf64_Chdr header;
        if (data.size() < sizeof(header)) throw FormatError("the file is damaged (section " + section.name + ")");
        std::memcpy(&header, data.data(), sizeof(header));
        data = decompress({data.data() + sizeof(header), data.size() - sizeof(header)}, header.ch_size, header.ch_type,
                          section.name);
    } else if (section.name.rfind(".zdebug_", 0) == 0 && data.size() >= 12 &&
               std::memcmp(data.data(), "ZLIB", 4) == 0) {
        std::uint64_t size = 0;
        for (int i = 4; i < 12; ++i) size = size << 8 | data[static_cast<std::size_t>(i)];
        data = decompress({data.data() + 12, data.size() - 12}, size, compressionZlib, section.name);
    }
    const auto& stored = loaded_[&section] = std::move(data);
    return {stored.data(), stored.size()};
}

ByteView ElfFile::contents(std::string_view name) {
    if (const ElfSection* section = find(name)) return contents(*section);
    constexpr std::string_view debugPrefix = ".debug_";
    if (name.substr(0, debugPrefix.size()) == debugPrefix)
        if (const ElfSection* section = find(".z" + std::string(name.substr(1)))) return contents(*section);
    return {};
}

void ElfFile::collectSymbols(std::string_view tableName, std::vector<ElfSymbol>& out, bool functionsOnly) {
    const ElfSection* table = find(tableName);
    if (!table || table->link >= sections_.size()) return;
    const ByteView entries = contents(*table);
    const ByteView names = contents(sections_[table->link]);
    const std::size_t count = entries.size / sizeof(Elf64_Sym);
    for (std::size_t i = 0; i < count; ++i) {
        Elf64_Sym symbol;
        std::memcpy(&symbol, entries.data + i * sizeof(symbol), sizeof(symbol));
        if (symbol.st_shndx == SHN_UNDEF || symbol.st_value == 0) continue;
        const auto type = ELF64_ST_TYPE(symbol.st_info);
        const bool function = type == STT_FUNC || type == STT_GNU_IFUNC;
        if (functionsOnly && !function) continue;
        out.push_back({symbol.st_value, symbol.st_size, textAt(names, symbol.st_name),
                       ELF64_ST_BIND(symbol.st_info) == STB_LOCAL});
    }
}

const std::vector<ElfSymbol>& ElfFile::functionSymbols() {
    if (!functions_) {
        std::vector<ElfSymbol> found;
        try {
            collectSymbols(".symtab", found, true);
            if (found.empty()) collectSymbols(".dynsym", found, true);
        } catch (const FormatError&) {
            // Symbols only improve the report. Without them it is still correct.
        }
        std::stable_sort(found.begin(), found.end(),
                         [](const ElfSymbol& a, const ElfSymbol& b) { return a.address < b.address; });
        functions_ = std::move(found);
    }
    return *functions_;
}

std::optional<std::uint64_t> ElfFile::symbolAddress(std::string_view name) {
    for (const char* table : {".symtab", ".dynsym"}) {
        std::vector<ElfSymbol> all;
        try {
            collectSymbols(table, all, false);
        } catch (const FormatError&) {
            continue;
        }
        for (const ElfSymbol& symbol : all)
            if (symbol.name == name) return symbol.address;
    }
    return std::nullopt;
}

std::optional<ElfSymbol> ElfFile::symbolAt(std::uint64_t address) {
    const auto& all = functionSymbols();
    auto next = std::upper_bound(all.begin(), all.end(), address,
                                 [](std::uint64_t value, const ElfSymbol& symbol) { return value < symbol.address; });
    if (next == all.begin()) return std::nullopt;
    const std::uint64_t start = std::prev(next)->address;
    while (next != all.begin() && std::prev(next)->address == start) --next;
    if (address == start || address - start < next->size) return *next;
    return std::nullopt;
}

bool ElfFile::isCode(std::uint64_t address) const {
    if (address == 0) return false;
    if (sections_.empty()) {
        for (const ElfSegment& segment : segments_)
            if (segment.type == PT_LOAD && (segment.flags & PF_X) && address >= segment.address &&
                address - segment.address < segment.fileSize)
                return true;
        return false;
    }
    for (const ElfSection& section : sections_)
        if ((section.flags & SHF_EXECINSTR) && address >= section.address && address - section.address < section.size)
            return true;
    return false;
}

std::vector<std::uint8_t> ElfFile::buildId() {
    std::uint64_t total = 0;
    for (const ElfSection& section : sections_) {
        if (section.type != SHT_NOTE) continue;
        if (section.size > mostNoteBytes - total) continue;
        total += section.size;
        try {
            const std::vector<std::uint8_t> notes = readRange(section.offset, section.size);
            Cursor cursor({notes.data(), notes.size()});
            while (cursor.size() - cursor.position() >= 12) {
                const std::uint32_t nameSize = cursor.u32();
                const std::uint32_t dataSize = cursor.u32();
                const std::uint32_t type = cursor.u32();
                const ByteView name = cursor.bytes((std::uint64_t{nameSize} + 3) & ~std::uint64_t{3});
                const ByteView data = cursor.bytes(dataSize);
                if (type == NT_GNU_BUILD_ID && nameSize == 4 && std::memcmp(name.data, "GNU", 4) == 0)
                    return {data.data, data.data + data.size};
                const std::uint64_t padding = (4 - dataSize % 4) % 4;
                if (padding > cursor.size() - cursor.position()) break;
                cursor.skip(padding);
            }
        } catch (const FormatError&) {
            continue;
        }
    }
    return {};
}

std::optional<ElfFile::DebugLink> ElfFile::debugLink() {
    const ElfSection* section = find(".gnu_debuglink");
    if (!section) return std::nullopt;
    const ByteView data = contents(*section);
    Cursor cursor(data);
    DebugLink link;
    link.name = std::string(cursor.text());
    cursor.seek((cursor.position() + 3) & ~std::uint64_t{3});
    link.crc = cursor.u32();
    return link;
}

std::optional<std::string> ElfFile::alternateDebugLink() {
    const ElfSection* section = find(".gnu_debugaltlink");
    if (!section) return std::nullopt;
    Cursor cursor(contents(*section));
    return std::string(cursor.text());
}

std::uint32_t ElfFile::crcOfFile() {
    uLong crc = crc32(0, nullptr, 0);
    constexpr std::uint64_t step = std::uint64_t{1} << 20;
    for (std::uint64_t offset = 0; offset < fileSize_; offset += step) {
        const auto part = readRange(offset, std::min(step, fileSize_ - offset));
        crc = crc32(crc, part.data(), static_cast<uInt>(part.size()));
    }
    return static_cast<std::uint32_t>(crc);
}

}  // namespace calltrace
