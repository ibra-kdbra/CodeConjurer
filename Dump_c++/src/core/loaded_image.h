// The memory of a program as it is after loading, worked out from the file without running anything.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "elf_file.h"

namespace abidump {

/// A position in the program. Linked files have one address space: `section` is 0 and `offset` the address.
/// Object files have one space per section.
struct Place {
    std::uint32_t section = 0;
    std::uint64_t offset = 0;

    friend bool operator==(const Place& a, const Place& b) { return a.section == b.section && a.offset == b.offset; }
    friend bool operator!=(const Place& a, const Place& b) { return !(a == b); }
    friend bool operator<(const Place& a, const Place& b) {
        return a.section != b.section ? a.section < b.section : a.offset < b.offset;
    }
};

/// What a word of a table means.
struct Word {
    enum class Kind {
        number,   ///< a plain value
        address,  ///< a position in this file: `place`
        import,   ///< the address of `symbol`, which another file defines
        fragment  ///< a relocation changes only a part of the word, so it is not one address
    };

    Kind kind = Kind::number;
    std::uint64_t number = 0;        ///< the value without relocation, or the address in a linked file
    Place place;                     ///< for Kind::address
    const Symbol* symbol = nullptr;  ///< the symbol that a relocation names, if it names one
    std::uint64_t addend = 0;        ///< what the relocation adds to the symbol
};

class LoadedImage {
public:
    /// Reads the relocations. `file` must outlive the image.
    explicit LoadedImage(const ElfFile& file);

    const ElfFile& file() const { return *file_; }

    /// Where a defined symbol is. The Thumb mark of ARM functions is removed.
    Place place_of(const Symbol& symbol) const;
    /// ARM marks Thumb code with the lowest bit of the address of a function; this removes the mark.
    Place code_place(Place place) const;

    /// The word at `place`; nothing if the file has no data there. Throws UnsupportedFile for a relocation whose
    /// effect is not known, because the value would be wrong.
    std::optional<Word> word_at(Place place) const;
    /// A number that is not subject to relocation.
    std::optional<std::uint64_t> number_at(Place place, unsigned width) const;
    /// Text that ends with a zero byte.
    std::optional<std::string_view> text_at(Place place, std::uint64_t limit) const;
    /// How many bytes the file has from `place` to the end of the section or segment.
    std::uint64_t data_behind(Place place) const;

    /// True if the loader fills this address with a copy from another library.
    bool is_copy(Place place) const { return !place.section && copies_.count(place.offset) != 0; }
    /// The section of a place, or null (a linked file without section headers, an address outside).
    const Section* section_of(Place place) const;
    /// `0x4011d0`, in object files `.text+0x40`.
    std::string describe(Place place) const;

private:
    struct Relocation {
        std::uint64_t offset = 0;
        std::uint64_t addend = 0;
        std::uint32_t type = 0;
        std::uint32_t symbol = 0;
        std::uint32_t list = 0;
    };

    std::optional<ByteView> data_at(Place place) const;
    void read_list(const RelocationList& list, std::uint32_t number, std::vector<Relocation>& into) const;
    void read_packed_list(const RelocationList& list);
    const std::vector<Relocation>& relocations_for(std::uint32_t section) const;
    Word relocated(const Relocation& relocation, Place place, std::uint64_t stored) const;
    std::uint64_t to_word(std::uint64_t value) const;

    const ElfFile* file_;
    std::vector<RelocationList> lists_;
    std::multimap<std::uint32_t, std::uint32_t> lists_of_section_;               // object files
    mutable std::map<std::uint32_t, std::vector<Relocation>> sorted_relocations_;  // by section, 0 for linked files
    std::vector<std::uint64_t> packed_;                                          // addresses from the packed form, sorted
    std::unordered_set<std::uint64_t> copies_;
};

}  // namespace abidump
