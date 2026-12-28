#include "elf_file.h"

#include <algorithm>
#include <map>

#include "elf_numbers.h"
#include "errors.h"
#include "machine.h"
#include "text.h"

namespace abidump {
namespace {

// Linkers store a name once if it is the end of a longer one, so the names can be longer in total than the string
// table. A factor far above of what that can give means that the file was made to keep a reader busy.
constexpr std::uint64_t max_name_reuse = 64;

std::string too_short(const std::string& what, std::uint64_t end, std::uint64_t size) {
    return what + " ends at " + hex(end) + ", but the file has only " + hex(size) + " bytes";
}

/// Offset plus size for a message; both are untrusted, so the sum may be larger than 64 bits.
std::uint64_t capped_sum(std::uint64_t a, std::uint64_t b) { return a > UINT64_MAX - b ? UINT64_MAX : a + b; }

/// Checks a table of `count` entries and returns its size in bytes.
std::uint64_t checked_table(const ByteView& file, const std::string& what, std::uint64_t offset, std::uint64_t entry_size,
                            std::uint64_t count) {
    const std::uint64_t size = count > UINT64_MAX / entry_size ? UINT64_MAX : count * entry_size;
    if (!file.contains(offset, size)) throw DamagedFile(too_short(what, capped_sum(offset, size), file.size()));
    return size;
}

bool looks_like(std::string_view bytes, std::string_view magic) { return starts_with(bytes, magic); }

std::string not_elf_message(std::string_view bytes) {
    if (bytes.empty()) return "the file is empty";
    std::string message = "not an ELF file";
    if (looks_like(bytes, "MZ")) message += " (it looks like a Windows program)";
    if (looks_like(bytes, "\xCF\xFA\xED\xFE") || looks_like(bytes, "\xCE\xFA\xED\xFE") ||
        looks_like(bytes, "\xCA\xFE\xBA\xBE")) {
        message += " (it looks like a macOS program)";
    }
    if (looks_like(bytes, "BC\xC0\xDE")) message += " (it looks like LLVM bitcode, the result of clang -flto)";
    return message;
}

}  // namespace

bool Section::has_data() const { return type != elf::sht_null && type != elf::sht_nobits; }

bool Symbol::is_code() const { return type == elf::stt_func || type == elf::stt_gnu_ifunc; }

std::string_view without_version(std::string_view name) {
    const std::size_t at = name.find('@');
    return at == std::string_view::npos || at == 0 ? name : name.substr(0, at);
}

ElfFile::ElfFile(ByteView bytes) : bytes_(bytes) {
    read_header();
    build_regions();
    for (const Section& section : sections_) {
        if (section.type == elf::sht_symtab && !full_) full_ = read_symbol_section(section);
        if (section.type == elf::sht_dynsym && !dynamic_) dynamic_ = read_symbol_section(section);
    }
    if (!dynamic_ && !is_object()) dynamic_ = read_symbols_of_loader();
}

void ElfFile::read_header() {
    const std::string_view text = bytes_.as_text();
    if (!starts_with(text, "\x7F" "ELF")) throw DamagedFile(not_elf_message(text));
    if (bytes_.size() < 16) throw DamagedFile(too_short("the ELF header", 52, bytes_.size()));
    const std::uint64_t file_class = number(4, 1), data = number(5, 1);
    if (file_class != 1 && file_class != 2) {
        throw DamagedFile("byte 4 of the ELF header must be 1 (32 bit) or 2 (64 bit), but is " + std::to_string(file_class));
    }
    if (data != 1 && data != 2) {
        throw DamagedFile("byte 5 of the ELF header must be 1 (little-endian) or 2 (big-endian), but is " +
                          std::to_string(data));
    }
    word_ = file_class == 2 ? 8 : 4;
    order_ = data == 1 ? ByteOrder::little : ByteOrder::big;
    const std::uint64_t header_size = word_ == 8 ? 64 : 52;
    if (bytes_.size() < header_size) throw DamagedFile(too_short("the ELF header", header_size, bytes_.size()));

    const std::uint64_t type = number(16, 2);
    machine_ = static_cast<std::uint16_t>(number(18, 2));
    if (type == elf::et_rel) {
        kind_ = FileKind::object;
    } else if (type == elf::et_exec) {
        kind_ = FileKind::program;
    } else if (type == elf::et_dyn) {
        kind_ = FileKind::shared;
    } else if (type == elf::et_core) {
        throw UnsupportedFile("a memory image of a crashed program (core file) has no symbols and is not supported");
    } else {
        throw UnsupportedFile("ELF files of type " + std::to_string(type) + " are not supported");
    }

    const std::uint64_t after_entry = 24 + word_;  // the entry address is the first field with the size of a word
    const std::uint64_t segments_offset = number(after_entry, word_);
    const std::uint64_t sections_offset = number(after_entry + word_, word_);
    const std::uint64_t counts = after_entry + 2 * word_ + 6;  // behind e_flags and e_ehsize
    const std::uint64_t segment_entry = number(counts, 2);
    std::uint64_t segment_count = number(counts + 2, 2);
    const std::uint64_t section_entry = number(counts + 4, 2);
    std::uint64_t section_count = number(counts + 6, 2);
    std::uint64_t names = number(counts + 8, 2);

    if (sections_offset != 0) {
        const std::uint64_t smallest = word_ == 8 ? 64 : 40;
        if (section_entry < smallest) {
            throw DamagedFile("the entries of the section header table must have at least " + std::to_string(smallest) +
                              " bytes, but the header says " + std::to_string(section_entry));
        }
        checked_table(bytes_, "the first section header", sections_offset, section_entry, 1);
        // Numbers that do not fit into 16 bits are in the first section header.
        const std::uint64_t size_field = sections_offset + 8 + 3 * word_;
        if (section_count == 0) section_count = number(size_field, word_);
        if (names == elf::shn_xindex) names = number(size_field + word_, 4);
        if (segment_count == elf::pn_xnum) segment_count = number(size_field + word_ + 4, 4);
        read_sections(sections_offset, section_entry, section_count, names);
    } else if (section_count != 0) {
        throw DamagedFile("the header counts " + counted(section_count, "section", "sections") +
                          ", but gives no position for their table");
    }
    if (segment_count != 0) read_segments(segments_offset, segment_entry, segment_count);
}

void ElfFile::read_sections(std::uint64_t offset, std::uint64_t entry_size, std::uint64_t count, std::uint64_t names) {
    checked_table(bytes_, "the section header table", offset, entry_size, count);
    if (count > UINT32_MAX) throw DamagedFile("the file claims " + std::to_string(count) + " sections");
    sections_.resize(static_cast<std::size_t>(count));
    std::vector<std::uint64_t> name_offsets(sections_.size());
    for (std::uint32_t i = 0; i < sections_.size(); ++i) {
        const std::uint64_t at = offset + i * entry_size;
        Section& section = sections_[i];
        section.number = i;
        name_offsets[i] = number(at, 4);
        section.type = static_cast<std::uint32_t>(number(at + 4, 4));
        section.flags = number(at + 8, word_);
        section.address = number(at + 8 + word_, word_);
        section.offset = number(at + 8 + 2 * word_, word_);
        section.size = number(at + 8 + 3 * word_, word_);
        section.link = static_cast<std::uint32_t>(number(at + 8 + 4 * word_, 4));
        section.info = static_cast<std::uint32_t>(number(at + 12 + 4 * word_, 4));
        section.entry_size = number(at + 16 + 5 * word_, word_);
    }

    std::uint64_t name_bytes = 0;
    if (names != elf::shn_undef) {
        if (names >= sections_.size()) {
            throw DamagedFile("the names of the sections should be in section " + std::to_string(names) +
                              ", but the file has only " + counted(count, "section", "sections"));
        }
        const Section& table = sections_[static_cast<std::size_t>(names)];
        if (table.type != elf::sht_strtab) {
            throw DamagedFile("section " + std::to_string(names) + " should hold the names of the sections, but is not a string table");
        }
        if (!bytes_.contains(table.offset, table.size)) {
            throw DamagedFile(too_short(section_title(table), capped_sum(table.offset, table.size), bytes_.size()));
        }
        const ByteView all_names = bytes_.part(table.offset, table.size);
        for (Section& section : sections_) {
            const std::uint64_t position = name_offsets[section.number];
            if (position == 0) continue;
            const auto name = all_names.terminated_text(position);
            if (!name) {
                throw DamagedFile("the name of section " + std::to_string(section.number) + " at " + hex(position) +
                                  " in section " + std::to_string(names) + " has no end");
            }
            section.name = *name;
            name_bytes += name->size();
            if (name_bytes / max_name_reuse > all_names.size()) {
                throw DamagedFile("the names of the sections overlap in a way that no linker produces");
            }
        }
    }

    for (const Section& section : sections_) {
        if (section.number == 0 || !section.has_data()) continue;
        if (!bytes_.contains(section.offset, section.size)) {
            throw DamagedFile(too_short(section_title(section), capped_sum(section.offset, section.size), bytes_.size()));
        }
    }
}

void ElfFile::read_segments(std::uint64_t offset, std::uint64_t entry_size, std::uint64_t count) {
    const std::uint64_t smallest = word_ == 8 ? 56 : 32;
    if (entry_size < smallest) {
        throw DamagedFile("the entries of the program header table must have at least " + std::to_string(smallest) +
                          " bytes, but the header says " + std::to_string(entry_size));
    }
    checked_table(bytes_, "the program header table", offset, entry_size, count);
    for (std::uint64_t i = 0; i < count; ++i) {
        const std::uint64_t at = offset + i * entry_size;
        Segment segment;
        segment.type = static_cast<std::uint32_t>(number(at, 4));
        // The two word sizes have the fields in a different order.
        if (word_ == 8) {
            segment.flags = static_cast<std::uint32_t>(number(at + 4, 4));
            segment.offset = number(at + 8, 8);
            segment.address = number(at + 16, 8);
            segment.file_size = number(at + 32, 8);
            segment.memory_size = number(at + 40, 8);
        } else {
            segment.offset = number(at + 4, 4);
            segment.address = number(at + 8, 4);
            segment.file_size = number(at + 16, 4);
            segment.memory_size = number(at + 20, 4);
            segment.flags = static_cast<std::uint32_t>(number(at + 24, 4));
        }
        if (segment.type != elf::pt_load && segment.type != elf::pt_dynamic) continue;
        // With sections their table is what counts: a file with only debug information may keep old numbers here.
        if (sections_.empty() && !bytes_.contains(segment.offset, segment.file_size)) {
            throw DamagedFile(too_short("program header " + std::to_string(i) + " describes a range that",
                                        capped_sum(segment.offset, segment.file_size), bytes_.size()));
        }
        segments_.push_back(segment);
    }
}

void ElfFile::build_regions() {
    if (is_object()) return;
    for (const Section& section : sections_) {
        if ((section.flags & elf::shf_alloc) == 0 || section.size == 0 || section.type == elf::sht_null) continue;
        // Thread-local memory without data has an address, but takes no room there.
        if ((section.flags & elf::shf_tls) != 0 && !section.has_data()) continue;
        regions_.push_back({section.address, section.size, section.offset, section.has_data() ? section.size : 0,
                            section.number, (section.flags & elf::shf_execinstr) != 0});
    }
    if (regions_.empty()) {
        for (const Segment& segment : segments_) {
            if (segment.type != elf::pt_load || segment.memory_size == 0) continue;
            if (!bytes_.contains(segment.offset, segment.file_size)) continue;
            regions_.push_back({segment.address, segment.memory_size, segment.offset,
                                std::min(segment.file_size, segment.memory_size), 0, (segment.flags & elf::pf_x) != 0});
        }
    }
    std::stable_sort(regions_.begin(), regions_.end(),
                     [](const Region& a, const Region& b) { return a.address < b.address; });
}

const Region* ElfFile::region_at(std::uint64_t address) const {
    auto next = std::upper_bound(regions_.begin(), regions_.end(), address,
                                 [](std::uint64_t value, const Region& region) { return value < region.address; });
    if (next == regions_.begin()) return nullptr;
    --next;
    return address - next->address < next->size ? &*next : nullptr;
}

std::string ElfFile::section_title(const Section& section) const {
    std::string title = "section " + std::to_string(section.number);
    if (!section.name.empty()) title += " (" + printable(section.name) + ")";
    return title;
}

std::string ElfFile::description() const {
    std::string text = machine_name(machine_);
    if (kind_ == FileKind::object) text += " object file";
    if (kind_ == FileKind::program) text += " program";
    if (kind_ == FileKind::shared) text += " shared library or position independent program";
    text += word_ == 8 ? ", 64 bit" : ", 32 bit";
    text += order_ == ByteOrder::little ? ", little-endian" : ", big-endian";
    return text;
}

// ---- symbols --------------------------------------------------------------------------------------------------------

void ElfFile::read_symbols(ByteView entries, std::uint64_t entry_size, ByteView names, ByteView long_numbers, const std::string& title,
                           SymbolTable& table) const {
    const std::uint64_t count = entries.size() / entry_size;
    table.symbols.reserve(static_cast<std::size_t>(count));
    std::uint64_t name_bytes = 0;
    for (std::uint64_t i = 0; i < count; ++i) {
        const std::uint64_t at = i * entry_size;
        Symbol symbol;
        const std::uint64_t name = entries.number(at, 4, order_);
        std::uint64_t info = 0, other = 0, section = 0;
        if (word_ == 8) {
            info = entries.number(at + 4, 1, order_);
            other = entries.number(at + 5, 1, order_);
            section = entries.number(at + 6, 2, order_);
            symbol.value = entries.number(at + 8, 8, order_);
            symbol.size = entries.number(at + 16, 8, order_);
        } else {
            symbol.value = entries.number(at + 4, 4, order_);
            symbol.size = entries.number(at + 8, 4, order_);
            info = entries.number(at + 12, 1, order_);
            other = entries.number(at + 13, 1, order_);
            section = entries.number(at + 14, 2, order_);
        }
        symbol.type = static_cast<std::uint8_t>(info & 15);
        symbol.binding = static_cast<std::uint8_t>(info >> 4);
        symbol.visibility = static_cast<std::uint8_t>(other & 3);

        if (name != 0) {
            const auto text = names.terminated_text(name);
            if (text) {
                symbol.name = *text;
                name_bytes += text->size();
                if (name_bytes / max_name_reuse > names.size()) {
                    throw DamagedFile(title + ": the names of the symbols overlap in a way that no linker produces");
                }
            } else {
                symbol.name_is_damaged = true;
                if (table.damaged_names++ == 0) table.damage = title + ": the name of symbol " + std::to_string(i);
            }
        }

        const bool is_long = section == elf::shn_xindex;
        if (is_long) {
            if (!long_numbers.contains(i * 4, 4)) {
                throw DamagedFile(title + ": symbol " + std::to_string(i) +
                                  " needs a table of long section numbers, which is missing or too short");
            }
            section = long_numbers.number(i * 4, 4, order_);
        }
        if (section == elf::shn_undef) {
            symbol.home = Symbol::Home::undefined;
        } else if (is_long || section < elf::shn_loreserve) {
            symbol.home = Symbol::Home::section;
            symbol.section = static_cast<std::uint32_t>(section);
        } else if (section == elf::shn_abs) {
            symbol.home = Symbol::Home::absolute;
        } else if (section == elf::shn_common) {
            symbol.home = Symbol::Home::common;
        } else {
            symbol.home = Symbol::Home::other;
        }
        table.symbols.push_back(symbol);
    }
    if (table.damaged_names != 0) {
        const std::string others = table.damaged_names > 1 ? " and " + counted(table.damaged_names - 1, "other", "others") + " are" : " is";
        table.damage += others + " outside of the string table or without an end";
    }
}

SymbolTable ElfFile::read_symbol_section(const Section& section) const {
    const std::string title = section_title(section);
    const std::uint64_t smallest = word_ == 8 ? 24 : 16;
    if (section.entry_size < smallest) {
        throw DamagedFile(title + ": the entries of a symbol table must have at least " + std::to_string(smallest) +
                          " bytes, but the section header says " + std::to_string(section.entry_size));
    }
    if (section.size % section.entry_size != 0) {
        throw DamagedFile(title + " has " + hex(section.size) + " bytes, which is not a multiple of its entry size " +
                          std::to_string(section.entry_size));
    }
    if (section.link >= sections_.size() || sections_[section.link].type != elf::sht_strtab) {
        throw DamagedFile(title + ": the names should be in section " + std::to_string(section.link) +
                          ", which is not a string table");
    }
    ByteView long_numbers;
    for (const Section& other : sections_) {
        if (other.type == elf::sht_symtab_shndx && other.link == section.number) {
            long_numbers = bytes_.part(other.offset, other.size);
            break;
        }
    }
    const Section& names = sections_[section.link];
    SymbolTable table;
    table.section = section.number;
    read_symbols(bytes_.part(section.offset, section.size), section.entry_size, bytes_.part(names.offset, names.size), long_numbers, title, table);
    if (section.type == elf::sht_symtab) {
        for (std::size_t i = 0; i < table.symbols.size(); ++i) {
            const Symbol& symbol = table.symbols[i];
            if (symbol.home == Symbol::Home::section && symbol.section >= sections_.size()) {
                throw DamagedFile(title + ": symbol " + std::to_string(i) + " is in section " + std::to_string(symbol.section) +
                                  ", but the file has only " + counted(sections_.size(), "section", "sections"));
            }
        }
    }
    return table;
}

// ---- what the dynamic loader sees -------------------------------------------------------------------------------------

struct ElfFile::DynamicSection {
    std::map<std::uint64_t, std::uint64_t> values;  // the first entry of each kind

    std::optional<std::uint64_t> find(std::uint64_t tag) const {
        const auto found = values.find(tag);
        if (found == values.end()) return std::nullopt;
        return found->second;
    }
};

std::optional<ElfFile::DynamicSection> ElfFile::dynamic_section() const {
    for (const Segment& segment : segments_) {
        if (segment.type != elf::pt_dynamic) continue;
        if (!bytes_.contains(segment.offset, segment.file_size)) return std::nullopt;
        DynamicSection dynamic;
        const std::uint64_t entry = 2 * word_;
        for (std::uint64_t at = 0; at + entry <= segment.file_size; at += entry) {
            const std::uint64_t tag = number(segment.offset + at, word_);
            if (tag == elf::dt_null) break;
            dynamic.values.emplace(tag, number(segment.offset + at + word_, word_));
        }
        return dynamic;
    }
    return std::nullopt;
}

std::optional<ByteView> ElfFile::loaded_bytes(std::uint64_t address) const {
    const Region* region = region_at(address);
    if (region == nullptr) return std::nullopt;
    const std::uint64_t inside = address - region->address;
    if (inside >= region->data_size) return std::nullopt;
    return bytes_.part(region->offset + inside, region->data_size - inside);
}

ByteView ElfFile::loaded_bytes(std::uint64_t address, std::uint64_t size, const char* what) const {
    const auto rest = loaded_bytes(address);
    if (!rest || rest->size() < size) {
        throw DamagedFile("the dynamic section places " + std::string(what) + " (" + hex(size) + " bytes) at address " +
                          hex(address) + ", where the file has no data of that size");
    }
    return rest->part(0, size);
}

/// The dynamic section does not contain the number of symbols. It follows from the hash tables.
std::uint64_t ElfFile::count_symbols_of_loader(const DynamicSection& dynamic) const {
    if (const auto address = dynamic.find(elf::dt_hash)) {
        // Two numbers of 32 bits: the size of the table of buckets and the number of symbols.
        return loaded_bytes(*address, 8, "the hash table").number(4, 4, order_);
    }
    if (const auto address = dynamic.find(elf::dt_gnu_hash)) {
        const auto table = loaded_bytes(*address);
        if (!table) throw DamagedFile("the dynamic section places the hash table at " + hex(*address) + ", where the file has no data");
        const std::uint64_t buckets = table->number(0, 4, order_), first = table->number(4, 4, order_),
                            filter_words = table->number(8, 4, order_);
        const std::uint64_t bucket_table = 16 + filter_words * word_;
        const std::uint64_t chains = bucket_table + buckets * 4;
        std::uint64_t last = 0;
        for (std::uint64_t i = 0; i < buckets; ++i) last = std::max(last, table->number(bucket_table + i * 4, 4, order_));
        if (last < first) return first;  // no symbol is exported; the ones before `first` are the undefined ones
        while ((table->number(chains + (last - first) * 4, 4, order_) & 1) == 0) ++last;
        return last + 1;
    }
    // Every linker writes the names directly behind the symbols.
    const std::uint64_t symbols = *dynamic.find(elf::dt_symtab), names = *dynamic.find(elf::dt_strtab);
    const std::uint64_t entry = dynamic.find(elf::dt_syment).value_or(word_ == 8 ? 24 : 16);
    return names > symbols && entry != 0 ? (names - symbols) / entry : 0;
}

std::optional<SymbolTable> ElfFile::read_symbols_of_loader() const {
    const auto dynamic = dynamic_section();
    if (!dynamic || !dynamic->find(elf::dt_symtab) || !dynamic->find(elf::dt_strtab)) return std::nullopt;
    const std::uint64_t smallest = word_ == 8 ? 24 : 16;
    const std::uint64_t entry = dynamic->find(elf::dt_syment).value_or(smallest);
    if (entry < smallest || entry > bytes_.size()) {
        throw DamagedFile("the dynamic section says that a symbol has " + std::to_string(entry) + " bytes");
    }
    const std::uint64_t count = count_symbols_of_loader(*dynamic);
    if (count > bytes_.size() / entry) {
        throw DamagedFile("the hash table of the dynamic symbols counts " + std::to_string(count) +
                          " symbols, more than the file can hold");
    }
    const ByteView names = loaded_bytes(*dynamic->find(elf::dt_strtab), dynamic->find(elf::dt_strsz).value_or(0), "the names of the symbols");
    SymbolTable table;
    read_symbols(loaded_bytes(*dynamic->find(elf::dt_symtab), count * entry, "the symbols"), entry, names, ByteView(), "the dynamic symbol table", table);
    return table;
}

// ---- relocations ----------------------------------------------------------------------------------------------------

const SymbolTable* ElfFile::symbols_of_section(std::uint32_t number) const {
    if (full_ && full_->section == number && number != 0) return &*full_;
    if (dynamic_ && dynamic_->section == number && number != 0) return &*dynamic_;
    return nullptr;
}

RelocationList ElfFile::relocations_of_section(const Section& section) const {
    const std::string title = section_title(section);
    RelocationList list;
    list.description = title;
    list.has_addends = section.type == elf::sht_rela;
    list.packed = section.type == elf::sht_relr || section.type == elf::sht_android_relr;
    list.data = bytes_.part(section.offset, section.size);
    list.target_section = section.info;
    const std::uint64_t smallest = list.packed ? word_ : (list.has_addends ? 3 : 2) * word_;
    // The packed form has no choice of the entry size, and some linkers leave the field empty.
    list.entry_size = list.packed ? word_ : section.entry_size;
    if (list.entry_size < smallest) {
        throw DamagedFile(title + ": relocations must have at least " + std::to_string(smallest) +
                          " bytes, but the section header says " + std::to_string(section.entry_size));
    }
    if (section.size % list.entry_size != 0) {
        throw DamagedFile(title + " has " + hex(section.size) + " bytes, which is not a multiple of its entry size " +
                          std::to_string(list.entry_size));
    }
    if (section.link != 0 && !list.packed) {
        list.symbols = symbols_of_section(section.link);
        if (list.symbols == nullptr) {
            throw DamagedFile(title + ": the symbols should be in section " + std::to_string(section.link) +
                              ", which is not a symbol table of this file");
        }
    }
    return list;
}

std::vector<RelocationList> ElfFile::loader_relocations() const {
    std::vector<RelocationList> lists;
    std::uint64_t total = 0;
    for (const Section& section : sections_) {
        // Sections that are not loaded hold what the linker has already done (ld --emit-relocs).
        if ((section.flags & elf::shf_alloc) == 0) continue;
        if (section.type == elf::sht_android_rel || section.type == elf::sht_android_rela || section.type == elf::sht_crel) {
            throw UnsupportedFile(section_title(section) + " uses a compressed form of relocations that is not supported");
        }
        const bool wanted = section.type == elf::sht_rel || section.type == elf::sht_rela || section.type == elf::sht_relr ||
                            section.type == elf::sht_android_relr;
        if (!wanted || section.size == 0) continue;
        lists.push_back(relocations_of_section(section));
        total += section.size;
        if (total > bytes_.size()) throw DamagedFile("the relocation sections overlap; together they are larger than the file");
    }
    if (!lists.empty()) return lists;

    const auto dynamic = dynamic_section();
    if (!dynamic) return lists;
    if (dynamic->find(elf::dt_android_rel) || dynamic->find(elf::dt_android_rela) || dynamic->find(elf::dt_crel)) {
        throw UnsupportedFile("the dynamic section uses a compressed form of relocations that is not supported");
    }
    const auto add = [&](std::uint64_t address_tag, std::uint64_t size_tag, std::uint64_t entry_tag, bool addends, bool packed,
                         const char* what) {
        const auto address = dynamic->find(address_tag);
        const std::uint64_t size = dynamic->find(size_tag).value_or(0);
        if (!address || size == 0) return;
        RelocationList list;
        list.description = what;
        list.has_addends = addends;
        list.packed = packed;
        const std::uint64_t smallest = packed ? word_ : (addends ? 3 : 2) * word_;
        list.entry_size = dynamic->find(entry_tag).value_or(smallest);
        if (list.entry_size < smallest) {
            throw DamagedFile("the dynamic section says that a relocation has " + std::to_string(list.entry_size) + " bytes");
        }
        list.data = loaded_bytes(*address, size, what);
        list.symbols = packed ? nullptr : dynamic_symbols();
        lists.push_back(list);
    };
    add(elf::dt_rela, elf::dt_relasz, elf::dt_relaent, true, false, "the relocations with addends");
    add(elf::dt_rel, elf::dt_relsz, elf::dt_relent, false, false, "the relocations without addends");
    add(elf::dt_relr, elf::dt_relrsz, elf::dt_relrent, false, true, "the packed relocations");
    add(elf::dt_android_relr, elf::dt_android_relrsz, elf::dt_relrent, false, true, "the packed relocations");
    return lists;
}

std::vector<RelocationList> ElfFile::object_relocations() const {
    std::vector<RelocationList> lists;
    std::uint64_t total = 0;
    for (const Section& section : sections_) {
        if (section.type != elf::sht_rel && section.type != elf::sht_rela && section.type != elf::sht_crel) continue;
        // Debug information has relocations as well; nobody asks for them here.
        if (section.info >= sections_.size()) {
            throw DamagedFile(section_title(section) + " belongs to section " + std::to_string(section.info) +
                              ", but the file has only " + counted(sections_.size(), "section", "sections"));
        }
        if ((sections_[section.info].flags & elf::shf_alloc) == 0 || section.size == 0) continue;
        if (section.type == elf::sht_crel) {
            throw UnsupportedFile(section_title(section) + " uses a compressed form of relocations that is not supported");
        }
        lists.push_back(relocations_of_section(section));
        total += section.size;
        if (total > bytes_.size()) throw DamagedFile("the relocation sections overlap; together they are larger than the file");
    }
    return lists;
}

}  // namespace abidump
