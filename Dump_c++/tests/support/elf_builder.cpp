#include "elf_builder.h"

#include <map>
#include <stdexcept>

namespace abidump::test {

void poke(Bytes& bytes, std::size_t offset, std::uint64_t value, unsigned width, bool big) {
    for (unsigned i = 0; i < width; ++i) {
        const unsigned shift = 8 * (big ? width - 1 - i : i);
        bytes.at(offset + i) = static_cast<unsigned char>(value >> shift);
    }
}

std::uint64_t peek(const Bytes& bytes, std::size_t offset, unsigned width, bool big) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < width; ++i) value = value << 8 | bytes.at(offset + (big ? i : width - 1 - i));
    return value;
}

Data& Data::number(std::uint64_t value, unsigned width) {
    bytes_.resize(bytes_.size() + width);
    poke(bytes_, bytes_.size() - width, value, width, format_.big);
    return *this;
}

Data& Data::text(const std::string& value) {
    bytes_.insert(bytes_.end(), value.begin(), value.end());
    bytes_.push_back(0);
    return *this;
}

Data& Data::raw(const Bytes& bytes) {
    bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
    return *this;
}

Data& Data::zeros(std::size_t count) {
    bytes_.resize(bytes_.size() + count);
    return *this;
}

std::uint32_t ElfBuilder::add(Section section) {
    sections_.push_back(std::move(section));
    return static_cast<std::uint32_t>(sections_.size() - 1);
}

std::uint32_t ElfBuilder::symbol_section() {
    if (symtab_ == 0) {
        symtab_ = add({".symtab", 2});
        strtab_ = add({".strtab", 3});
        sections_[symtab_].link = strtab_;
        shndx_ = add({".symtab_shndx", 18});
        sections_[shndx_].link = symtab_;
        sections_[shndx_].entry_size = 4;
    }
    return symtab_;
}

std::uint32_t ElfBuilder::dynamic_symbol_section() {
    if (dynsym_ == 0) {
        dynsym_ = add({".dynsym", 11, 2, dynamic_symbol_address});
        dynstr_ = add({".dynstr", 3, 2, dynamic_string_address});
        sections_[dynsym_].link = dynstr_;
    }
    return dynsym_;
}

std::uint32_t ElfBuilder::add_symbol(Symbol symbol) {
    symbol_section();
    symbols_.push_back(std::move(symbol));
    return static_cast<std::uint32_t>(symbols_.size());
}

std::uint32_t ElfBuilder::add_dynamic_symbol(Symbol symbol) {
    dynamic_symbol_section();
    dynamic_symbols_.push_back(std::move(symbol));
    return static_cast<std::uint32_t>(dynamic_symbols_.size());
}

Bytes ElfBuilder::symbol_entries(const std::vector<Symbol>& symbols, Data& names, Data& long_numbers, bool& needs_long_numbers) const {
    Data entries(format_);
    names.text("");
    std::map<std::string, std::size_t> known = {{"", 0}};
    entries.zeros((format_.word == 8 ? 24 : 16) + extra_symbol_bytes);
    long_numbers.number(0, 4);
    for (const Symbol& symbol : symbols) {
        const auto [entry, is_new] = known.emplace(symbol.name, names.size());
        if (is_new) names.text(symbol.name);
        // The special numbers from 0xfff1 on are meant as such; sections with such a number need the second table.
        const bool is_special = symbol.section == 0xfff1 || symbol.section == 0xfff2;
        const bool is_long = !is_special && symbol.section >= 0xff00;
        needs_long_numbers = needs_long_numbers || is_long;
        long_numbers.number(is_long ? symbol.section : 0, 4);
        const std::uint64_t info = symbol.binding << 4 | symbol.type, section = is_long ? 0xffff : symbol.section;
        entries.number(entry->second, 4);
        if (format_.word == 8) {
            entries.number(info, 1).number(symbol.visibility, 1).number(section, 2).number(symbol.value, 8).number(symbol.size, 8);
        } else {
            entries.number(symbol.value, 4).number(symbol.size, 4).number(info, 1).number(symbol.visibility, 1).number(section, 2);
        }
        entries.zeros(extra_symbol_bytes);
    }
    return entries.bytes();
}

Bytes ElfBuilder::build() {
    const bool wide = format_.word == 8;
    const std::uint64_t symbol_size = (wide ? 24 : 16) + extra_symbol_bytes;
    if (symtab_ != 0) {
        Data names(format_), long_numbers(format_);
        bool needs_long_numbers = false;
        sections_[symtab_].data = symbol_entries(symbols_, names, long_numbers, needs_long_numbers);
        sections_[symtab_].entry_size = symbol_size;
        sections_[symtab_].info = 1;
        sections_[strtab_].data = names.bytes();
        sections_[shndx_].data = needs_long_numbers ? long_numbers.bytes() : Bytes();
        if (!needs_long_numbers) sections_[shndx_].type = 0;  // an unused entry
    }
    if (dynsym_ != 0) {
        Data names(format_), long_numbers(format_);
        bool needs_long_numbers = false;
        sections_[dynsym_].data = symbol_entries(dynamic_symbols_, names, long_numbers, needs_long_numbers);
        if (needs_long_numbers) throw std::logic_error("dynamic symbols with long section numbers are not supported here");
        sections_[dynsym_].entry_size = symbol_size;
        sections_[dynsym_].info = 1;
        sections_[dynstr_].data = names.bytes();
    }
    Data section_names(format_);
    section_names.text("");
    std::vector<std::size_t> name_offsets(sections_.size());
    std::uint32_t names_number = 0;
    if (with_section_headers) {
        names_number = add({".shstrtab", 3});
        name_offsets.resize(sections_.size());
        for (std::size_t i = 1; i < sections_.size(); ++i) {
            name_offsets[i] = section_names.size();
            section_names.text(sections_[i].name);
        }
        sections_[names_number].data = section_names.bytes();
    }

    const std::size_t header_size = wide ? 64 : 52, segment_size = wide ? 56 : 32;
    const std::size_t entry_size = (wide ? 64 : 40) + extra_header_bytes;
    fields_.clear();
    Data file(format_);
    const auto field = [&](const std::string& name, std::uint64_t value, unsigned width) {
        fields_.push_back({name, file.size(), width});
        file.number(value, width);
    };

    // The positions are needed before the headers are written.
    std::vector<std::uint64_t> offsets(sections_.size());
    std::uint64_t at = header_size + segments_.size() * segment_size;
    const auto place = [&](std::size_t i) {
        at = (at + 15) / 16 * 16 + (sections_[i].address % 16);  // also shows that addresses and positions are unrelated
        offsets[i] = at;
        sections_[i].offset = at;
        at += sections_[i].data.size();
    };
    for (std::size_t i = 1; i < sections_.size(); ++i) {
        if (!(symbols_last && i == symtab_)) place(i);
    }
    std::uint64_t headers = 0;
    if (with_section_headers) {
        at += bytes_before_section_headers;
        headers = at;
        at += sections_.size() * entry_size;
    }
    if (symbols_last && symtab_ != 0) place(symtab_);

    file.raw({0x7f, 'E', 'L', 'F'});
    field("class", wide ? 2 : 1, 1);
    field("byte order", format_.big ? 2 : 1, 1);
    field("version of the identification", 1, 1);
    file.zeros(9);
    field("e_type", type_, 2);
    field("e_machine", format_.machine, 2);
    field("e_version", 1, 4);
    field("e_entry", 0, format_.word);
    field("e_phoff", segments_.empty() ? 0 : header_size, format_.word);
    field("e_shoff", headers, format_.word);
    field("e_flags", 0, 4);
    field("e_ehsize", header_size, 2);
    field("e_phentsize", segment_size, 2);
    field("e_phnum", segments_.size(), 2);
    field("e_shentsize", entry_size, 2);
    // Numbers that do not fit are in the first section header.
    const std::size_t count = with_section_headers ? sections_.size() : 0;
    field("e_shnum", count < 0xff00 ? count : 0, 2);
    field("e_shstrndx", names_number < 0xff00 ? names_number : 0xffff, 2);

    for (const Segment& segment : segments_) {
        const Section& section = sections_[segment.section];
        const std::uint64_t memory = section.type == 8 ? section.memory_size : section.data.size();
        const std::string name = "segment for " + section.name + ": ";
        field(name + "p_type", segment.type, 4);
        if (wide) field(name + "p_flags", segment.flags, 4);
        field(name + "p_offset", offsets[segment.section], format_.word);
        field(name + "p_vaddr", section.address, format_.word);
        file.word(section.address);
        field(name + "p_filesz", section.data.size(), format_.word);
        field(name + "p_memsz", memory, format_.word);
        if (!wide) field(name + "p_flags", segment.flags, 4);
        field(name + "p_align", 1, format_.word);
    }

    const auto write_data = [&](std::size_t i) {
        file.zeros(static_cast<std::size_t>(offsets[i]) - file.size());
        file.raw(sections_[i].data);
    };
    for (std::size_t i = 1; i < sections_.size(); ++i) {
        if (!(symbols_last && i == symtab_)) write_data(i);
    }
    if (with_section_headers) {
        file.zeros(static_cast<std::size_t>(headers) - file.size());
        for (std::size_t i = 0; i < sections_.size(); ++i) {
            const Section& section = sections_[i];
            const std::string name = "section " + std::to_string(i) + " " + section.name + ": ";
            const bool is_first = i == 0;
            field(name + "sh_name", name_offsets[i], 4);
            field(name + "sh_type", is_first ? 0 : section.type, 4);
            field(name + "sh_flags", section.flags, format_.word);
            field(name + "sh_addr", section.address, format_.word);
            field(name + "sh_offset", offsets[i], format_.word);
            const std::uint64_t size = section.type == 8 ? section.memory_size : section.data.size();
            field(name + "sh_size", is_first && count >= 0xff00 ? count : is_first ? 0 : size, format_.word);
            field(name + "sh_link", is_first && names_number >= 0xff00 ? names_number : section.link, 4);
            field(name + "sh_info", section.info, 4);
            field(name + "sh_addralign", 1, format_.word);
            field(name + "sh_entsize", section.entry_size, format_.word);
            file.zeros(extra_header_bytes);
        }
        sections_.pop_back();  // the names; build() can be called again
    }
    if (symbols_last && symtab_ != 0) write_data(symtab_);
    return file.bytes();
}

}  // namespace abidump::test
