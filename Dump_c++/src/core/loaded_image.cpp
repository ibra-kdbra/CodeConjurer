#include "loaded_image.h"

#include <algorithm>

#include "elf_numbers.h"
#include "errors.h"
#include "machine.h"
#include "text.h"

namespace abidump {

LoadedImage::LoadedImage(const ElfFile& file) : file_(&file) {
    if (file.is_object()) {
        lists_ = file.object_relocations();
        for (std::uint32_t i = 0; i < lists_.size(); ++i) lists_of_section_.emplace(lists_[i].target_section, i);
        return;  // read section by section when somebody asks: most of them belong to code
    }
    lists_ = file.loader_relocations();
    std::vector<Relocation>& all = sorted_relocations_[0];
    for (std::uint32_t i = 0; i < lists_.size(); ++i) {
        if (lists_[i].packed) {
            read_packed_list(lists_[i]);
        } else {
            read_list(lists_[i], i, all);
        }
    }
    std::stable_sort(all.begin(), all.end(), [](const Relocation& a, const Relocation& b) { return a.offset < b.offset; });
    std::sort(packed_.begin(), packed_.end());
    for (const Relocation& relocation : all) {
        if (relocation_effect(file.machine(), relocation.type, file.word_size()) == RelocationEffect::copy) {
            copies_.insert(relocation.offset);
        }
    }
}

std::uint64_t LoadedImage::to_word(std::uint64_t value) const {
    return file_->word_size() == 8 ? value : value & 0xffffffffu;
}

void LoadedImage::read_list(const RelocationList& list, std::uint32_t number, std::vector<Relocation>& into) const {
    const unsigned word = file_->word_size();
    const ByteOrder order = file_->byte_order();
    const std::uint64_t count = list.data.size() / list.entry_size;
    into.reserve(into.size() + static_cast<std::size_t>(count));
    for (std::uint64_t i = 0; i < count; ++i) {
        const std::uint64_t at = i * list.entry_size;
        Relocation relocation;
        relocation.offset = list.data.number(at, word, order);
        const std::uint64_t info = list.data.number(at + word, word, order);
        relocation.symbol = static_cast<std::uint32_t>(word == 8 ? info >> 32 : info >> 8);
        relocation.type = static_cast<std::uint32_t>(word == 8 ? info & 0xffffffffu : info & 0xffu);
        if (list.has_addends) relocation.addend = list.data.number(at + 2 * word, word, order);
        relocation.list = number;
        into.push_back(relocation);
    }
}

/// The packed form lists addresses in rising order. An even entry is an address; an odd one is a bit map for the
/// words that follow the last address, 63 (or 31) of them in each entry.
void LoadedImage::read_packed_list(const RelocationList& list) {
    const unsigned word = file_->word_size();
    const unsigned mapped_words = 8 * word - 1;
    const std::uint64_t most = file_->bytes().size() / word;
    std::uint64_t next = 0;
    const auto add = [&](std::uint64_t address) {
        // Each address stands for a different word that is in the file.
        if (packed_.size() >= most) throw DamagedFile(list.description + " names more words than the file has");
        packed_.push_back(address);
    };
    for (std::uint64_t at = 0; at + word <= list.data.size(); at += word) {
        std::uint64_t entry = list.data.number(at, word, file_->byte_order());
        if ((entry & 1) == 0) {
            add(entry);
            next = to_word(entry + word);
            continue;
        }
        for (unsigned bit = 0; bit < mapped_words; ++bit) {
            entry >>= 1;
            if (entry == 0) break;
            if ((entry & 1) != 0) add(to_word(next + std::uint64_t{bit} * word));
        }
        next = to_word(next + std::uint64_t{mapped_words} * word);
    }
}

const std::vector<LoadedImage::Relocation>& LoadedImage::relocations_for(std::uint32_t section) const {
    const auto known = sorted_relocations_.find(section);
    if (known != sorted_relocations_.end()) return known->second;
    std::vector<Relocation>& relocations = sorted_relocations_[section];
    const auto range = lists_of_section_.equal_range(section);
    for (auto i = range.first; i != range.second; ++i) read_list(lists_[i->second], i->second, relocations);
    std::stable_sort(relocations.begin(), relocations.end(),
                     [](const Relocation& a, const Relocation& b) { return a.offset < b.offset; });
    return relocations;
}

Place LoadedImage::code_place(Place place) const {
    if (file_->machine() == elf::em_arm) place.offset &= ~std::uint64_t{1};
    return place;
}

Place LoadedImage::place_of(const Symbol& symbol) const {
    const Place place{file_->is_object() ? symbol.section : 0, symbol.value};
    return symbol.is_code() ? code_place(place) : place;
}

std::optional<ByteView> LoadedImage::data_at(Place place) const {
    if (file_->is_object()) {
        if (place.section >= file_->sections().size()) return std::nullopt;
        const Section& section = file_->sections()[place.section];
        if (!section.has_data() || place.offset >= section.size) return std::nullopt;
        return file_->bytes().part(section.offset + place.offset, section.size - place.offset);
    }
    const Region* region = file_->region_at(place.offset);
    if (region == nullptr) return std::nullopt;
    const std::uint64_t inside = place.offset - region->address;
    if (inside >= region->data_size) return std::nullopt;
    return file_->bytes().part(region->offset + inside, region->data_size - inside);
}

std::uint64_t LoadedImage::data_behind(Place place) const {
    const auto data = data_at(place);
    return data ? data->size() : 0;
}

std::optional<std::uint64_t> LoadedImage::number_at(Place place, unsigned width) const {
    const auto data = data_at(place);
    if (!data || data->size() < width) return std::nullopt;
    return data->number(0, width, file_->byte_order());
}

std::optional<std::string_view> LoadedImage::text_at(Place place, std::uint64_t limit) const {
    const auto data = data_at(place);
    if (!data) return std::nullopt;
    return data->terminated_text(0, limit);
}

std::optional<Word> LoadedImage::word_at(Place place) const {
    const unsigned size = file_->word_size();
    const auto stored = number_at(place, size);
    if (!stored) return std::nullopt;

    const std::vector<Relocation>& relocations = relocations_for(place.section);
    auto entry = std::lower_bound(relocations.begin(), relocations.end(), place.offset,
                                  [](const Relocation& relocation, std::uint64_t offset) { return relocation.offset < offset; });
    const Relocation* found = nullptr;
    for (; entry != relocations.end() && entry->offset - place.offset < size; ++entry) {
        if (relocation_effect(file_->machine(), entry->type, size) == RelocationEffect::none) continue;
        if (entry->offset != place.offset) {
            Word word;
            word.kind = Word::Kind::fragment;
            word.number = *stored;
            return word;
        }
        if (found != nullptr) {
            throw UnsupportedFile("two relocations change the word at " + describe(place) + "; its value is not known");
        }
        found = &*entry;
    }
    if (found != nullptr) return relocated(*found, place, *stored);

    Word word;
    word.number = *stored;
    const bool packed = !file_->is_object() && std::binary_search(packed_.begin(), packed_.end(), place.offset);
    // In a program with a fixed address the linker has already written the addresses.
    const bool linked = file_->kind() == FileKind::program && *stored != 0 && file_->region_at(*stored) != nullptr;
    if (packed || linked) {
        word.kind = Word::Kind::address;
        word.place = Place{0, *stored};
    }
    return word;
}

Word LoadedImage::relocated(const Relocation& relocation, Place place, std::uint64_t stored) const {
    const RelocationList& list = lists_[relocation.list];
    const RelocationEffect effect = relocation_effect(file_->machine(), relocation.type, file_->word_size());
    const std::uint64_t addend = list.has_addends ? relocation.addend : stored;
    Word word;
    word.number = stored;
    word.addend = addend;

    const bool inside_only = effect == RelocationEffect::relative || effect == RelocationEffect::resolver;
    if (inside_only && !file_->is_object()) {
        word.kind = Word::Kind::address;
        word.number = to_word(addend);
        word.place = Place{0, word.number};
        return word;
    }
    if (effect != RelocationEffect::symbol) {
        const std::string machine = machine_name(file_->machine());
        if (!has_known_relocations(file_->machine())) {
            throw UnsupportedFile("the table at " + describe(place) + " is filled by relocations of " + machine +
                                  ", which are not known to this program");
        }
        throw UnsupportedFile("relocation type " + std::to_string(relocation.type) + " of " + machine + " at " +
                              describe(place) + " is not supported");
    }

    if (relocation.symbol == 0) {  // no symbol: the addend alone
        word.kind = file_->is_object() ? Word::Kind::number : Word::Kind::address;
        word.number = to_word(addend);
        word.place = Place{0, word.number};
        return word;
    }
    if (list.symbols == nullptr || relocation.symbol >= list.symbols->symbols.size()) {
        throw DamagedFile(list.description + ": the relocation at " + describe(place) + " uses symbol " +
                          std::to_string(relocation.symbol) + ", which does not exist");
    }
    const Symbol& symbol = list.symbols->symbols[relocation.symbol];
    const bool positioned = symbol.home == Symbol::Home::section || (!file_->is_object() && symbol.defined());
    if (symbol.type != elf::stt_section) word.symbol = &symbol;
    if (positioned) {
        word.kind = Word::Kind::address;
        word.place = Place{file_->is_object() ? symbol.section : 0, to_word(symbol.value + addend)};
        word.number = word.place.offset;
    } else {
        word.kind = Word::Kind::import;
        word.symbol = &symbol;
    }
    return word;
}

const Section* LoadedImage::section_of(Place place) const {
    const std::vector<Section>& sections = file_->sections();
    std::uint32_t number = place.section;
    if (!file_->is_object()) {
        const Region* region = file_->region_at(place.offset);
        number = region == nullptr ? 0 : region->section;
    }
    return number == 0 || number >= sections.size() ? nullptr : &sections[number];
}

std::string LoadedImage::describe(Place place) const {
    if (!file_->is_object()) return hex(place.offset);
    const Section* section = section_of(place);
    std::string name = section == nullptr || section->name.empty() ? "section " + std::to_string(place.section)
                                                                   : printable(section->name);
    return name + "+" + hex(place.offset);
}

}  // namespace abidump
