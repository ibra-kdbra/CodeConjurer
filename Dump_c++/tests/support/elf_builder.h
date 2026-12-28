// Writes ELF files byte by byte, so that the tests do not depend on a compiler for every machine and can make files that
// no compiler would write. It shares no code and no constants with the library under test.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace abidump::test {

using Bytes = std::vector<unsigned char>;

struct Format {
    unsigned word = 8;  ///< bytes of an address: 4 or 8
    bool big = false;   ///< byte order
    std::uint16_t machine = 62;
};

/// A list of bytes with numbers in the byte order of the file.
class Data {
public:
    explicit Data(Format format) : format_(format) {}

    Data& number(std::uint64_t value, unsigned width);
    Data& word(std::uint64_t value) { return number(value, format_.word); }
    Data& text(const std::string& value);  ///< with a zero byte behind it
    Data& raw(const Bytes& bytes);
    Data& zeros(std::size_t count);

    std::size_t size() const { return bytes_.size(); }
    const Bytes& bytes() const { return bytes_; }

private:
    Format format_;
    Bytes bytes_;
};

/// Overwrites a number in a finished file.
void poke(Bytes& bytes, std::size_t offset, std::uint64_t value, unsigned width, bool big = false);
std::uint64_t peek(const Bytes& bytes, std::size_t offset, unsigned width, bool big = false);

class ElfBuilder {
public:
    struct Section {
        std::string name;
        std::uint32_t type = 1;  // PROGBITS
        std::uint64_t flags = 0, address = 0;
        Bytes data = {};
        std::uint64_t memory_size = 0;  ///< for sections without data in the file (type 8)
        std::uint32_t link = 0, info = 0;
        std::uint64_t entry_size = 0;
        std::uint64_t offset = 0;  ///< filled by build()
    };
    struct Symbol {
        std::string name;
        std::uint64_t value = 0, size = 0;
        unsigned type = 0, binding = 1, visibility = 0;
        std::uint32_t section = 0;  ///< number from add(), or one of the special ones: 0, 0xfff1, 0xfff2
    };
    struct Segment {
        std::uint32_t type = 1, flags = 0;
        std::uint32_t section = 0;  ///< covers this section, which must have an address
    };
    /// A number in one of the headers, for tests that damage it.
    struct Field {
        std::string name;
        std::size_t offset = 0;
        unsigned width = 0;
    };

    static constexpr std::uint16_t object = 1, program = 2, shared = 3;
    static constexpr unsigned notype = 0, data_object = 1, function = 2, section_symbol = 3, file_symbol = 4, common = 5, tls = 6;
    static constexpr unsigned local = 0, global = 1, weak = 2;

    ElfBuilder(Format format, std::uint16_t type) : format_(format), type_(type), sections_(1) {}

    Format format() const { return format_; }

    /// Returns the number of the section; the first one is 1.
    std::uint32_t add(Section section);
    Section& section(std::uint32_t number) { return sections_[number]; }
    /// Returns the number of the symbol in its table; the first one is 1.
    std::uint32_t add_symbol(Symbol symbol);
    std::uint32_t add_dynamic_symbol(Symbol symbol);
    void add_segment(Segment segment) { segments_.push_back(segment); }

    /// The numbers of the sections with the symbols, for relocation sections that refer to them.
    std::uint32_t symbol_section();
    std::uint32_t dynamic_symbol_section();

    // Things that are allowed, but unusual.
    std::size_t bytes_before_section_headers = 0;  ///< moves the headers to an odd position
    std::size_t extra_symbol_bytes = 0;            ///< makes each symbol entry larger
    std::size_t extra_header_bytes = 0;            ///< makes each section header larger
    bool with_section_headers = true;
    bool symbols_last = false;                     ///< nothing stands behind the full symbol table
    std::uint64_t dynamic_symbol_address = 0;      ///< address of .dynsym if a loader has to find it
    std::uint64_t dynamic_string_address = 0;

    Bytes build();
    /// The header fields of the file that build() returned last.
    const std::vector<Field>& fields() const { return fields_; }

private:
    Bytes symbol_entries(const std::vector<Symbol>& symbols, Data& names, Data& long_numbers, bool& needs_long_numbers) const;

    Format format_;
    std::uint16_t type_;
    std::vector<Section> sections_;
    std::vector<Symbol> symbols_, dynamic_symbols_;
    std::vector<Segment> segments_;
    std::uint32_t symtab_ = 0, strtab_ = 0, dynsym_ = 0, dynstr_ = 0, shndx_ = 0;
    std::vector<Field> fields_;
};

}  // namespace abidump::test
