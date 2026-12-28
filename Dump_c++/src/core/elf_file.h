// The structure of an ELF file: header, sections, segments, symbol tables and where the relocations are.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "byte_view.h"

namespace abidump {

enum class FileKind { object, program, shared };

struct Section {
    std::uint32_t number = 0;
    std::string_view name;
    std::uint32_t type = 0;
    std::uint64_t flags = 0, address = 0, offset = 0, size = 0, entry_size = 0;
    std::uint32_t link = 0, info = 0;

    /// False for sections that only reserve memory (.bss) and in files that hold nothing but debug information.
    bool has_data() const;
};

struct Segment {
    std::uint32_t type = 0, flags = 0;
    std::uint64_t offset = 0, address = 0, file_size = 0, memory_size = 0;
};

struct Symbol {
    enum class Home : std::uint8_t { undefined, section, absolute, common, other };

    std::string_view name;  ///< as in the file; may carry a version behind `@`
    std::uint64_t value = 0, size = 0;
    std::uint32_t section = 0;  ///< only meaningful for Home::section
    Home home = Home::undefined;
    std::uint8_t type = 0, binding = 0, visibility = 0;
    bool name_is_damaged = false;

    bool defined() const { return home != Home::undefined; }
    bool is_code() const;
};

struct SymbolTable {
    std::vector<Symbol> symbols;
    std::uint32_t section = 0;  ///< number of its section, 0 if it was found through the program headers
    std::size_t damaged_names = 0;
    std::string damage;  ///< where the first damaged name is and how many there are; empty if there is none
};

/// A list of relocations that has been located, but not read yet.
struct RelocationList {
    std::string description;  ///< for messages
    ByteView data;
    std::uint64_t entry_size = 0;
    bool has_addends = false;
    bool packed = false;                   ///< the bit map form (RELR)
    const SymbolTable* symbols = nullptr;  ///< null if the entries must not name a symbol
    std::uint32_t target_section = 0;      ///< object files: the section it changes
};

/// An address range of the loaded program and the bytes of the file behind it.
struct Region {
    std::uint64_t address = 0, size = 0, offset = 0;
    std::uint64_t data_size = 0;  ///< the first bytes of the range that come from the file
    std::uint32_t section = 0;    ///< 0 if the range comes from a program header
    bool executable = false;
};

/// A checked view of an ELF file in memory. The bytes must stay alive as long as the object and everything
/// that was taken from it. All functions throw DamagedFile or UnsupportedFile, never read outside the bytes, and
/// need memory in proportion to the file.
class ElfFile {
public:
    explicit ElfFile(ByteView bytes);

    ByteView bytes() const { return bytes_; }
    ByteOrder byte_order() const { return order_; }
    unsigned word_size() const { return word_; }
    std::uint16_t machine() const { return machine_; }
    FileKind kind() const { return kind_; }
    bool is_object() const { return kind_ == FileKind::object; }
    /// `x86-64 shared library, 64 bit, little-endian`
    std::string description() const;

    const std::vector<Section>& sections() const { return sections_; }
    /// `section 14 (.dynstr)`
    std::string section_title(const Section& section) const;

    /// The table that `strip` removes; null if the file has none.
    const SymbolTable* full_symbols() const { return full_ ? &*full_ : nullptr; }
    /// The table for the dynamic loader; null if the file has none.
    const SymbolTable* dynamic_symbols() const { return dynamic_ ? &*dynamic_ : nullptr; }

    /// Linked files: the relocations that the dynamic loader applies.
    std::vector<RelocationList> loader_relocations() const;
    /// Object files: the relocations of all sections.
    std::vector<RelocationList> object_relocations() const;

    /// Linked files: the memory of the program, sorted by address.
    const std::vector<Region>& regions() const { return regions_; }
    /// The region with this address, or null.
    const Region* region_at(std::uint64_t address) const;

private:
    struct DynamicSection;

    std::uint64_t number(std::uint64_t offset, unsigned width) const { return bytes_.number(offset, width, order_); }
    void read_header();
    void read_sections(std::uint64_t offset, std::uint64_t entry_size, std::uint64_t count, std::uint64_t names);
    void read_segments(std::uint64_t offset, std::uint64_t entry_size, std::uint64_t count);
    void build_regions();
    SymbolTable read_symbol_section(const Section& section) const;
    std::optional<SymbolTable> read_symbols_of_loader() const;
    void read_symbols(ByteView entries, std::uint64_t entry_size, ByteView names, ByteView long_numbers,
                      const std::string& title, SymbolTable& table) const;
    std::optional<DynamicSection> dynamic_section() const;
    std::optional<ByteView> loaded_bytes(std::uint64_t address) const;
    ByteView loaded_bytes(std::uint64_t address, std::uint64_t size, const char* what) const;
    std::uint64_t count_symbols_of_loader(const DynamicSection& dynamic) const;
    const SymbolTable* symbols_of_section(std::uint32_t number) const;
    RelocationList relocations_of_section(const Section& section) const;

    ByteView bytes_;
    ByteOrder order_ = ByteOrder::little;
    unsigned word_ = 8;
    std::uint16_t machine_ = 0;
    FileKind kind_ = FileKind::object;
    std::vector<Section> sections_;
    std::vector<Segment> segments_;
    std::vector<Region> regions_;
    std::optional<SymbolTable> full_, dynamic_;
};

/// `name` without the version behind `@`, which linkers add to names in the full symbol table.
std::string_view without_version(std::string_view name);

}  // namespace abidump
