#include "virtual_tables.h"

#include <algorithm>
#include <set>

#include "elf_numbers.h"
#include "errors.h"
#include "machine.h"
#include "text.h"

// The symbol of a virtual table covers a group of tables, one for the class and one for each base class that needs its
// own. In words, each of them is
//
//   [offsets for calls through virtual bases ...] [offsets of virtual bases ...]
//   [distance to the start of the object] [type information] [function 0] [function 1] ...
//
// and nothing in the file says where one ends and the next begins. Three facts make it certain nevertheless: the size of
// the whole group is known, the word for the type information is the same in all tables of the group, and the type
// information tells how many offsets there are. Only zeros are ambiguous (an offset of zero or a function slot
// without a function); the functions words_in_front() and find_ends() deal with them.

namespace abidump {
namespace {

constexpr int max_nested_layouts = 32;
constexpr std::size_t max_subobjects = 4096;
constexpr std::uint64_t max_steps = 20'000'000;
// The same table can have several names. More than this factor above the file is not a sum of real tables.
constexpr std::uint64_t max_table_reuse = 4;

const char relative_slots[] =
    " has slots of 32 bits that are relative to the table (clang -fexperimental-relative-c++-abi-vtables); this form is "
    "not supported";

}  // namespace

TableReader::TableReader(const LoadedImage& image, const SymbolIndex& symbols, const ClassCatalog& classes)
    : image_(&image), symbols_(&symbols), classes_(&classes), steps_left_(max_steps) {}

// ---- single words ---------------------------------------------------------------------------------------------------

std::int64_t TableReader::as_signed(const Word& word) const {
    return image_->file().word_size() == 8 ? static_cast<std::int64_t>(word.number)
                                           : static_cast<std::int32_t>(static_cast<std::uint32_t>(word.number));
}

bool TableReader::is_type_information(const Word& word) const {
    if (word.kind == Word::Kind::import) return starts_with(word.symbol->name, "_ZTI");
    if (word.kind != Word::Kind::address) return false;
    if (classes_->at(word.place) != nullptr) return true;
    if (word.symbol != nullptr) return starts_with(word.symbol->name, "_ZTI");
    const SymbolIndex::Range symbols = symbols_->at(word.place);
    if (!symbols.empty()) return starts_with((*symbols.begin())->name, "_ZTI");
    // Without any name: functions are in executable memory, except on machines where a pointer to a function leads to a
    // small description of it. In a program at a low address the word could be an offset.
    const ElfFile& file = image_->file();
    if (!has_known_relocations(file.machine()) || file.machine() == elf::em_ppc64) return false;
    if (file.kind() == FileKind::program && word.place.offset <= 0xffff) return false;
    if (const Section* section = image_->section_of(word.place)) return section->has_data() && (section->flags & elf::shf_execinstr) == 0;
    const Region* region = file.region_at(word.place.offset);
    return region != nullptr && !region->executable;
}

/// Whether the word is certainly not an offset. In a program with a fixed address an offset could by accident have the
/// value of an address, if the program starts near address 0 as on small processors.
bool TableReader::is_function_address(const Word& word) const {
    if (word.kind == Word::Kind::import) return true;
    if (word.kind != Word::Kind::address) return false;
    if (image_->file().kind() != FileKind::program || word.symbol != nullptr) return true;
    if (!symbols_->at(image_->code_place(word.place)).empty()) return true;
    const Region* region = image_->file().region_at(word.place.offset);
    return region != nullptr && region->executable && word.place.offset > 0xffff;
}

// ---- finding the parts of a group -----------------------------------------------------------------------------------

TableReader::Presence TableReader::presence(const Symbol& symbol) const {
    if (!symbol.defined() || image_->is_copy(image_->place_of(symbol))) return Presence::elsewhere;
    const Place place = image_->place_of(symbol);
    if (image_->data_behind(place) != 0) return Presence::here;
    const ElfFile& file = image_->file();
    if (file.is_object()) {
        const bool no_data = place.section < file.sections().size() && !file.sections()[place.section].has_data();
        return no_data ? Presence::without_data : Presence::here;
    }
    return file.region_at(place.offset) != nullptr ? Presence::without_data : Presence::here;
}

std::optional<TableReader::Layout> TableReader::read_layout(const Symbol& symbol, std::string& problem) const {
    const Place place = image_->place_of(symbol);
    const std::uint64_t word = image_->file().word_size();
    const std::uint64_t available = image_->data_behind(place);
    const std::string title = printable(without_version(symbol.name)) + " at " + image_->describe(place);
    Layout layout;
    layout.size = symbol.size;
    if (available == 0) {
        problem = title + " is outside of the data of all sections";
        return std::nullopt;
    }
    if (symbol.size == 0) {
        layout.size = available;
        const auto next = symbols_->next_position(place);
        const bool ends_at_symbol = next && *next - place.offset < available;
        if (ends_at_symbol) layout.size = *next - place.offset;
        layout.size -= layout.size % word;
        layout.remarks.push_back(std::string("the file does not record the size; the table is shown up to the ") +
                                 (ends_at_symbol ? "next symbol" : "end of the section"));
    }
    if (layout.size > available) {
        problem = title + " should have " + hex(layout.size) + " bytes, but its section ends after " + hex(available);
        return std::nullopt;
    }
    if (word == 8 && layout.size % 8 == 4) throw UnsupportedFile(title + relative_slots);
    if (layout.size % word != 0 || layout.size < 2 * word) {
        problem = title + " has " + hex(layout.size) + " bytes, which cannot be a table of addresses with " +
                  std::to_string(word) + " bytes each";
        return std::nullopt;
    }

    const std::size_t count = static_cast<std::size_t>(layout.size / word);
    layout.words.reserve(count);
    bool any_address = false, any_large = false;
    for (std::size_t i = 0; i < count; ++i) {
        const auto value = image_->word_at(Place{place.section, place.offset + i * word});
        if (!value) throw DamagedFile(title + " ends unexpectedly");
        if (value->kind == Word::Kind::fragment) throw UnsupportedFile(title + relative_slots);
        any_address = any_address || value->kind != Word::Kind::number;
        const std::int64_t number = as_signed(*value);
        any_large = any_large || number > INT32_MAX || number < INT32_MIN;
        layout.words.push_back(*value);
    }
    // After linking, relative slots are plain numbers. No table in the usual form is without any address and at the same
    // time full of numbers that are too large for offsets in an object.
    if (word == 8 && !any_address && any_large) throw UnsupportedFile(title + relative_slots);

    if (starts_with(symbol.name, "_ZTT")) {
        layout.parts.push_back({0, 0, count, 0});
        return layout;
    }
    // The type information is the first address in the group; only offsets are in front of it.
    std::size_t marker = 1;
    while (marker < count && !is_type_information(layout.words[marker]) && !is_function_address(layout.words[marker])) ++marker;
    if (marker < count && is_type_information(layout.words[marker])) {
        split_with_type_information(layout, marker);
    } else {
        split_without_type_information(layout, symbol);
    }
    return layout;
}

void TableReader::add_part(Layout& layout, const Bounds& part) {
    if (layout.parts.size() == max_subobjects) {
        throw DamagedFile("a virtual table has more than " + std::to_string(max_subobjects) + " parts");
    }
    layout.parts.push_back(part);
}

void TableReader::split_with_type_information(Layout& layout, std::size_t marker) const {
    const Word& wanted = layout.words[marker];
    layout.has_type_information = true;
    if (wanted.kind == Word::Kind::address) layout.info = classes_->at(wanted.place);
    const auto same = [&](const Word& word) {
        if (word.kind != wanted.kind) return false;
        if (word.kind == Word::Kind::import) return word.symbol->name == wanted.symbol->name;
        return word.place == wanted.place;
    };
    for (std::size_t i = marker; i < layout.words.size(); ++i) {
        if (!same(layout.words[i])) continue;
        Bounds part;
        part.start = layout.parts.empty() ? 0 : layout.parts.back().slots;  // corrected by find_ends()
        part.slots = i + 1;
        part.end = layout.words.size();
        part.offset = subtract(0, as_signed(layout.words[i - 1]));
        add_part(layout, part);
    }
    std::vector<Subobject> bases;
    if (layout.info != nullptr && layout.parts.size() > 1) bases = subobjects(*layout.info, layout);
    find_ends(layout, bases);
}

/// Works out where the slots of each part end. The last part ends with the group; the others are found from back to front.
void TableReader::find_ends(Layout& layout, const std::vector<Subobject>& bases) const {
    for (std::size_t k = layout.parts.size() - 1; k-- > 0;) {
        Bounds& part = layout.parts[k];
        Bounds& next = layout.parts[k + 1];
        const std::size_t limit = next.slots - 2;  // the distance and the type information are certain
        std::size_t least = part.slots;            // behind the last address
        for (std::size_t i = part.slots; i < limit; ++i) {
            if (is_function_address(layout.words[i])) least = i + 1;
        }
        std::size_t most = least;  // zeros behind it can belong to both sides
        while (most < limit && layout.words[most].kind == Word::Kind::number && layout.words[most].number == 0) ++most;

        std::size_t end = least;
        if (most > least) {
            bool certain = false;
            // The part of a base class has as many slots as the table of this class itself.
            if (const Subobject* owner = k > 0 ? owner_of_part(bases, part.offset, *symbols_) : nullptr) {
                if (const Layout* own = own_layout(owner->info, owner->type); own != nullptr && own->remarks.empty() && !own->parts.empty()) {
                    end = part.slots + (own->parts[0].end - own->parts[0].slots);
                    certain = end >= least && end <= most;
                }
            }
            if (!certain) {
                Interval front = words_in_front(layout, k + 1, bases);
                front.least = std::max(front.least, limit - most);
                front.most = std::min(front.most, limit - least);
                certain = front.least == front.most;
                if (certain) end = limit - front.least;
            }
            if (!certain) {
                if (const auto known = end_by_destructors(layout, k, bases, least, most)) {
                    end = *known;
                    certain = true;
                }
            }
            if (!certain) {
                end = least;
                layout.remarks.push_back(
                    "part " + std::to_string(k + 1) + " may have up to " + counted(most - least, "more empty row", "more empty rows") +
                    " at its end; the file does not tell whether these zeros are slots");
            }
        }
        part.end = end;
        next.start = end;
    }
}

/// Whether two empty slots of a part one after the other can only be the destructors of a class with pure virtual functions.
/// If a class shares its table with a virtual base class, but the whole object has this base class at another place, the
/// slots of the functions of the base class are not used and can be empty as well.
bool TableReader::empty_slots_are_destructors(const Layout& layout, std::size_t part, const std::vector<Subobject>& bases) const {
    if (part == 0) return true;
    const Subobject* owner = owner_of_part(bases, layout.parts[part].offset, *symbols_);
    if (owner == nullptr || owner->info == nullptr) return false;
    const auto virtual_bases = classes_->count_virtual_bases(*owner->info, steps_left_);
    return virtual_bases && *virtual_bases == 0;
}

/// The last way to tell empty slots from offsets of zero. In the part of the class itself, compilers leave slots empty only for
/// the two destructors of a class with pure virtual functions. If the part has its destructors already, there are no further
/// empty slots; and the first part has slots for them if any other part has. Nothing if neither helps.
std::optional<std::size_t> TableReader::end_by_destructors(const Layout& layout, std::size_t part, const std::vector<Subobject>& bases,
                                                           std::size_t least, std::size_t most) const {
    const auto has_destructors = [&](std::size_t which, std::size_t to) {
        std::optional<bool> empty_ones;  // only worked out when it matters
        for (std::size_t i = layout.parts[which].slots; i < to; ++i) {
            const SlotName name = slot_name(layout.words[i]);
            if (name.is_destructor) return true;
            if (!name.is_empty || i + 1 >= to || !slot_name(layout.words[i + 1]).is_empty) continue;
            if (!empty_ones) empty_ones = empty_slots_are_destructors(layout, which, bases);
            if (*empty_ones) return true;
        }
        return false;
    };
    if (part != 0 && !empty_slots_are_destructors(layout, part, bases)) return std::nullopt;
    if (has_destructors(part, least)) return least;
    if (part != 0) return std::nullopt;
    // Of the parts behind it only the ends are uncertain, never the area up to the last function.
    for (std::size_t k = 1; k < layout.parts.size(); ++k) {
        const std::size_t limit = k + 1 < layout.parts.size() ? layout.parts[k + 1].slots - 2 : layout.words.size();
        std::size_t end = layout.parts[k].slots;
        for (std::size_t i = end; i < limit; ++i) {
            if (is_function_address(layout.words[i])) end = i + 1;
        }
        if (k + 1 == layout.parts.size()) end = limit;
        if (has_destructors(k, end)) return least + 2 <= most ? std::optional<std::size_t>(least + 2) : std::nullopt;
    }
    return std::nullopt;
}

/// How many offsets can stand in front of the two fixed words of a part. Empty if nothing is known about it.
///
/// The first part of the class's own table has the same offsets, and there nothing else is in front of them: one for each
/// virtual base class and, if the class shares its start with a virtual base class, one for each function of that one.
/// If the class is itself a virtual base class, there is one more for each of its functions that has none yet, including
/// those of its own base classes that are not virtual ones. Functions that override each other share an offset, and so do
/// the two destructors.
TableReader::Interval TableReader::words_in_front(const Layout& layout, std::size_t part, const std::vector<Subobject>& bases) const {
    const Interval unknown{1, 0};
    const Subobject* owner = owner_of_part(bases, layout.parts[part].offset, *symbols_);
    if (owner == nullptr || owner->info == nullptr) return unknown;
    const auto virtual_bases = classes_->count_virtual_bases(*owner->info, steps_left_);
    if (!virtual_bases) return unknown;
    if (!owner->is_virtual && *virtual_bases == 0) return {0, 0};
    const Layout* own = own_layout(owner->info, owner->type);
    if (own != nullptr && (!own->has_type_information || own->parts.empty())) own = nullptr;
    if (!owner->is_virtual) {
        if (own == nullptr) return {*virtual_bases, SIZE_MAX};
        return {own->parts[0].slots - 2, own->parts[0].slots - 2};
    }

    // The class's own table describes the same slots and can have a name where this table has none.
    const std::int64_t start = layout.parts[part].offset;
    const auto names_of_part = [&](const Bounds& bounds) {
        const Bounds* same = nullptr;
        for (std::size_t i = 0; own != nullptr && i < own->parts.size(); ++i) {
            if (own->parts[i].offset == subtract(bounds.offset, start)) same = &own->parts[i];
        }
        std::vector<SlotName> names(bounds.end - bounds.slots);
        for (std::size_t i = 0; i < names.size(); ++i) {
            names[i] = slot_name(layout.words[bounds.slots + i]);
            if (!names[i].function.empty()) continue;
            if (same != nullptr && i < same->end - same->slots) {
                names[i] = slot_name(own->words[same->slots + i]);
            } else if (*virtual_bases != 0) {
                names[i].is_empty = false;  // it may be a slot that is not used, see empty_slots_are_destructors()
            }
        }
        return names;
    };

    const std::vector<SlotName> main = names_of_part(layout.parts[part]);
    std::set<MemberSignature> signatures;
    bool has_destructor = false, may_have_destructor = false, all_known = true;
    std::size_t repeated = 0;  // a function that returns a pointer to its own class can have a second slot
    for (std::size_t i = 0; i < main.size(); ++i) {
        has_destructor = has_destructor || main[i].is_destructor;
        const MemberSignature signature = member_signature(main[i].function);
        if (!signatures.insert(signature).second && !signature.empty()) ++repeated;
        all_known = all_known && (main[i].is_destructor || !signature.empty());
        if (i + 1 == main.size() || !main[i].function.empty() || !main[i + 1].function.empty()) continue;
        may_have_destructor = true;
        // GCC leaves the two destructors of a class with pure virtual functions empty, because no complete object of
        // this class can exist.
        has_destructor = has_destructor || (main[i].is_empty && main[i + 1].is_empty);
    }
    const std::size_t functions = main.size() - repeated;
    Interval count{*virtual_bases + functions, *virtual_bases + functions};
    if (has_destructor || may_have_destructor) --count.least;
    if (has_destructor) --count.most;

    std::vector<std::pair<const ClassInfo*, std::int64_t>> waiting = {{owner->info, start}};
    std::set<std::int64_t> offsets = {start};
    while (!waiting.empty()) {
        const auto [info, offset] = waiting.back();
        waiting.pop_back();
        for (const BaseClass& base : info->bases) {
            if (base.is_virtual) continue;
            if (!base.info || steps_left_ == 0 || offsets.size() > max_subobjects) return unknown;
            --steps_left_;
            waiting.push_back({&classes_->classes()[*base.info], add(offset, base.offset)});
            offsets.insert(add(offset, base.offset));
        }
    }
    for (const Bounds& bounds : layout.parts) {
        if (steps_left_ == 0) return unknown;
        --steps_left_;
        if (bounds.offset == start || offsets.count(bounds.offset) == 0) continue;
        const std::vector<SlotName> names = names_of_part(bounds);
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (i + 1 < names.size() && names[i].is_empty && names[i + 1].is_empty) {
                ++i;  // the destructors have been counted
                continue;
            }
            const MemberSignature signature = member_signature(names[i].function);
            if (names[i].is_destructor || (!signature.empty() && !signatures.insert(signature).second)) continue;
            // Without a complete name it may be one of the functions above.
            all_known = all_known && !signature.empty();
            if (all_known) ++count.least;
            ++count.most;
        }
    }
    return count;
}

TableReader::SlotName TableReader::slot_name(const Word& word) const {
    const Row row = make_row(word, {}, false, false);
    SlotName name;
    name.is_empty = row.kind == Row::Kind::empty;
    if (row.kind != Row::Kind::function) return name;
    name.function = without_version(row.symbol->name);
    name.is_destructor = destructor_ending(name.function) != DestructorKind::none;
    return name;
}

void TableReader::split_without_type_information(Layout& layout, const Symbol& symbol) const {
    const std::vector<Word>& words = layout.words;
    const std::size_t count = words.size();
    const auto number = [&](std::size_t i) { return words[i].kind == Word::Kind::number ? as_signed(words[i]) : 0; };
    const auto is_zero = [&](std::size_t i) { return words[i].kind == Word::Kind::number && words[i].number == 0; };

    // A class with virtual base classes has a table of tables. It points at the first slot of every part that has
    // offsets in front of it, so nothing has to be guessed there.
    std::vector<std::size_t> starts;
    const std::string_view name = without_version(symbol.name);
    if (starts_with(name, "_ZTV")) {
        const Symbol* pointers = symbols_->find("_ZTT" + std::string(name.substr(4)));
        if (pointers != nullptr && pointers->defined() && presence(*pointers) == Presence::here) {
            const std::uint64_t word = image_->file().word_size();
            const Place table = image_->place_of(symbol), place = image_->place_of(*pointers);
            const std::uint64_t entries = std::min(pointers->size, image_->data_behind(place)) / word;
            for (std::uint64_t i = 0; i < entries && steps_left_ != 0; ++i, --steps_left_) {
                const auto entry = image_->word_at(Place{place.section, place.offset + i * word});
                if (!entry || entry->kind != Word::Kind::address || entry->place.section != table.section) continue;
                const std::uint64_t distance = entry->place.offset - table.offset;
                if (distance >= 2 * word && distance < layout.size && distance % word == 0) {
                    starts.push_back(static_cast<std::size_t>(distance / word));
                }
            }
            std::sort(starts.begin(), starts.end());
            starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
        }
    }
    const bool has_offsets = !starts.empty() || number(0) != 0 || !is_zero(1);
    if (starts.empty()) {
        std::size_t first = 2;
        // Offsets without a table of tables: the functions begin with the first address.
        while (has_offsets && first < count && !is_function_address(words[first])) ++first;
        starts.push_back(std::min(first, count));
    }

    // Parts without offsets in front begin with a negative distance and a zero. The offsets in front of the next known part
    // look similar, but there is no function between them and that part.
    const auto last_function = [&](std::size_t from, std::size_t to) {
        while (to > from && !is_function_address(words[to - 1])) --to;
        return to;
    };
    for (std::size_t k = 0; k < starts.size(); ++k) {
        const bool is_last = k + 1 == starts.size();
        const std::size_t limit = is_last ? count : starts[k + 1] - 2;
        const std::size_t certain = is_last ? limit : last_function(starts[k], limit);
        std::vector<std::size_t> slots = {starts[k]};
        for (std::size_t i = starts[k] + 1; i + 1 < certain; ++i) {
            if (number(i) < 0 && is_zero(i + 1)) slots.push_back(i + 2);
        }
        for (const std::size_t first : slots) {
            Bounds part;
            part.start = layout.parts.empty() ? 0 : first - 2;
            part.slots = first;
            part.end = limit;
            part.offset = subtract(0, number(first - 2));
            if (!layout.parts.empty() && layout.parts.back().end > part.start) layout.parts.back().end = part.start;
            add_part(layout, part);
        }
    }

    // Only a class with pure virtual functions has empty slots, so in all others the zeros are offsets.
    // The empty ones are the destructors; if they have functions, the compiler left nothing empty.
    bool pure = false, has_destructor = false;
    for (const Word& word : words) {
        pure = pure || make_row(word, {}, false, false).kind == Row::Kind::pure_virtual;
        has_destructor = has_destructor || slot_name(word).is_destructor;
    }
    const bool has_empty_slots = pure && !has_destructor;
    for (std::size_t k = 0; k + 1 < layout.parts.size(); ++k) {
        Bounds& part = layout.parts[k];
        Bounds& next = layout.parts[k + 1];
        const std::size_t limit = next.slots - 2;
        if (!has_offsets || !std::binary_search(starts.begin(), starts.end(), next.slots)) continue;  // no offsets in front of it
        const std::size_t least = last_function(part.slots, limit);
        std::size_t most = least;
        while (most < limit && is_zero(most)) ++most;
        part.end = least;
        if (has_empty_slots && most > least) {
            if (const auto known = end_by_destructors(layout, k, {}, least, most)) {
                part.end = *known;
            } else {
                layout.remarks.push_back("part " + std::to_string(k + 1) +
                                         " may have more empty rows at its end; without type information the file does not tell");
            }
        }
        next.start = part.end;
        // A distance, no type information and two empty slots; or four offsets.
        for (std::size_t i = part.end; has_empty_slots && i + 4 <= limit; ++i) {
            if (number(i) >= 0 || !is_zero(i + 1) || !is_zero(i + 2) || !is_zero(i + 3)) continue;
            layout.remarks.push_back("between part " + std::to_string(k + 1) + " and part " + std::to_string(k + 2) +
                                     " there may be a part with empty rows only; without type information the file does not tell");
            break;
        }
    }
}

/// The layout of the class's own table; null if it is not known. `info` is null if only the name is known.
const TableReader::Layout* TableReader::own_layout(const ClassInfo* info, std::string_view type) const {
    const Symbol* symbol = info != nullptr ? classes_->table_of(*info) : nullptr;
    if (symbol == nullptr) symbol = symbols_->find("_ZTV" + std::string(type));
    if (symbol == nullptr) return nullptr;
    // Another class can have the same name, if both are in unnamed namespaces.
    const auto checked = [&](const std::optional<Layout>& layout) -> const Layout* {
        const bool other_class = layout && info != nullptr && layout->info != nullptr && layout->info != info;
        return layout && !other_class ? &*layout : nullptr;
    };
    // The empty entry also answers questions that come back to this class while its layout is being worked out.
    const auto [known, is_new] = layouts_.try_emplace(symbol);
    std::optional<Layout>& entry = known->second;
    if (!is_new) return checked(entry);
    if (presence(*symbol) != Presence::here || nested_layouts_ >= max_nested_layouts) return nullptr;
    layout_bytes_ += std::min(symbol->size, image_->data_behind(image_->place_of(*symbol)));
    check_total_size(layout_bytes_);
    ++nested_layouts_;
    std::string problem;
    try {
        entry = read_layout(*symbol, problem);
    } catch (const DamagedFile&) {  // read() reports the table
        --nested_layouts_;
        if (is_too_much(layout_bytes_)) throw;
        return nullptr;
    } catch (...) {
        --nested_layouts_;
        throw;
    }
    --nested_layouts_;
    return checked(entry);
}

bool TableReader::is_too_much(std::uint64_t bytes) const { return bytes / max_table_reuse > image_->file().bytes().size(); }

void TableReader::check_total_size(std::uint64_t bytes) const {
    if (is_too_much(bytes)) throw DamagedFile("the virtual tables overlap; together they are much larger than the file");
}

// ---- base classes ---------------------------------------------------------------------------------------------------

std::optional<std::int64_t> TableReader::virtual_offset(const Layout& layout, std::int64_t object_offset, std::int64_t distance) const {
    const std::int64_t word = image_->file().word_size();
    for (const Bounds& part : layout.parts) {
        if (part.offset != object_offset) continue;
        if (distance >= 0 || distance % word != 0) return std::nullopt;
        const std::int64_t index = static_cast<std::int64_t>(part.slots) + distance / word;
        if (index < static_cast<std::int64_t>(part.start)) return std::nullopt;
        const Word& found = layout.words[static_cast<std::size_t>(index)];
        const std::int64_t value = as_signed(found);
        if (found.kind == Word::Kind::import || value > INT32_MAX || value < INT32_MIN) return std::nullopt;
        return add(object_offset, value);
    }
    return std::nullopt;
}

std::vector<TableReader::Subobject> TableReader::subobjects(const ClassInfo& info, const Layout& layout) const {
    std::vector<Subobject> found;
    std::map<std::pair<std::string_view, std::int64_t>, std::size_t> known;
    const auto add_bases = [&](const ClassInfo& derived, std::int64_t offset, bool is_whole_object) {
        for (const BaseClass& base : derived.bases) {
            if (steps_left_ == 0 || found.size() >= max_subobjects) return;
            --steps_left_;
            Subobject next;
            next.info = base.info ? &classes_->classes()[*base.info] : nullptr;
            next.type = base.type;
            next.is_virtual = base.is_virtual;
            if (base.is_virtual) {
                const auto position = virtual_offset(layout, offset, base.offset);
                if (!position) continue;
                next.offset = *position;
            } else {
                next.offset = add(offset, base.offset);
            }
            next.shares_start = !is_whole_object && next.offset == offset;
            const auto [entry, is_new] = known.emplace(std::make_pair(next.type, next.offset), found.size());
            if (is_new) {
                found.push_back(next);
            } else {
                found[entry->second].shares_start |= next.shares_start;
                found[entry->second].is_virtual |= next.is_virtual;
            }
        }
    };
    add_bases(info, 0, true);
    for (std::size_t i = 0; i < found.size(); ++i) {
        if (found[i].info != nullptr) add_bases(*found[i].info, found[i].offset, false);
    }
    return found;
}

std::optional<std::int64_t> TableReader::virtual_base_offset(const ClassInfo& info, std::int64_t object_offset,
                                                             const BaseClass& base) const {
    const Layout* layout = own_layout(&info, info.type);
    return layout == nullptr ? std::nullopt : virtual_offset(*layout, object_offset, base.offset);
}

/// The base class whose part of the object starts at `offset`. Several base classes can start there because each contains
/// the next; the outermost one has the table.
const TableReader::Subobject* TableReader::owner_of_part(const std::vector<Subobject>& bases, std::int64_t offset,
                                                         const SymbolIndex& symbols) {
    const Subobject* best = nullptr;
    const auto quality = [&](const Subobject& base) {
        const bool has_table = symbols.find("_ZTV" + std::string(base.type)) != nullptr;
        return (base.shares_start ? 0 : 2) + (has_table ? 1 : 0);  // an empty class without functions can also start there
    };
    int best_quality = -1, left = 16;
    for (const Subobject& base : bases) {
        if (base.offset != offset || left-- <= 0) continue;
        const int now = quality(base);
        if (now > best_quality) {
            best = &base;
            best_quality = now;
        }
    }
    return best;
}

// ---- contents -------------------------------------------------------------------------------------------------------

Row TableReader::make_row(const Word& word, const std::vector<std::string_view>& types, bool after_complete_destructor,
                          bool aliases) const {
    Row row;
    row.value = word.number;
    if (word.kind == Word::Kind::number || word.kind == Word::Kind::fragment) {
        row.kind = word.number == 0 ? Row::Kind::empty : Row::Kind::number;
        return row;
    }
    if (word.kind == Word::Kind::import) {
        row.symbol = word.symbol;
        row.addend = word.addend;
        row.elsewhere = true;
    } else {
        row.place = image_->code_place(word.place);
        const SymbolIndex::Range here = symbols_->at(*row.place);
        const bool named_directly = word.symbol != nullptr && image_->place_of(*word.symbol) == *row.place && word.symbol->defined();
        if (named_directly && !word.symbol->name.empty()) {
            row.symbol = word.symbol;
        } else if (!here.empty()) {
            row.symbol = *here.begin();
            const std::string_view first = without_version(row.symbol->name);
            const bool mark = first == "__cxa_pure_virtual" || first == "__cxa_deleted_virtual";
            // Several functions with identical code can share an address. A member of the class itself is the most
            // likely one, then a member of a base class.
            if (here.size() > 1 && !mark) {
                for (const std::string_view type : types) {
                    if (const Symbol* member = symbols_->member_at(*row.place, type)) {
                        row.symbol = member;
                        break;
                    }
                }
                const DestructorKind kind = destructor_ending(row.symbol->name);
                const DestructorKind wanted = after_complete_destructor ? DestructorKind::deleting : DestructorKind::complete;
                if (kind != DestructorKind::none && kind != wanted) {
                    int left = 16;
                    for (const Symbol* other : here) {
                        if (left-- == 0) break;
                        const std::string_view a = without_version(other->name), b = without_version(row.symbol->name);
                        if (destructor_ending(a) == wanted && a.size() == b.size() && a.substr(0, a.size() - 3) == b.substr(0, b.size() - 3)) {
                            row.symbol = other;
                            break;
                        }
                    }
                }
            }
        }
        if (row.symbol != nullptr) row.elsewhere = !row.symbol->defined();
        if (!named_directly && here.size() > 1) row.shares_address = shares_address(*row.symbol, here, types);
        if (aliases) {
            for (const Symbol* other : here) {
                if (row.aliases.size() >= max_alias_names) break;
                if (row.symbol == nullptr || other->name != row.symbol->name) row.aliases.push_back(other);
            }
        }
    }
    if (row.symbol == nullptr) {
        row.kind = Row::Kind::unnamed;
        return row;
    }
    const std::string_view name = without_version(row.symbol->name);
    row.kind = name == "__cxa_pure_virtual"      ? Row::Kind::pure_virtual
               : name == "__cxa_deleted_virtual" ? Row::Kind::deleted_virtual
                                                 : Row::Kind::function;
    return row;
}

/// Whether another function than `chosen` could be meant as well. The functions in a table are members of the class or of its
/// base classes, so if `chosen` is one, all others are out of the question.
bool TableReader::shares_address(const Symbol& chosen, const SymbolIndex::Range& here, const std::vector<std::string_view>& types) const {
    const auto is_member = [&](const Symbol& symbol) {
        return std::any_of(types.begin(), types.end(), [&](std::string_view type) {
            if (steps_left_ != 0) --steps_left_;
            return steps_left_ != 0 && is_member_of(symbol.name, type);
        });
    };
    if (!chosen.is_code()) return false;
    std::optional<bool> only_members;
    int left = 16;
    for (const Symbol* other : here) {
        if (left-- == 0) break;
        if (!other->is_code() || same_function(other->name, chosen.name)) continue;
        if (!only_members) only_members = is_member(chosen);
        if (!*only_members || is_member(*other)) return true;
    }
    return false;
}

/// Whether a virtual base class may lie at the start of a complete object of this class and share its table.
bool TableReader::may_start_with_virtual_base(const ClassInfo& info) const {
    const auto count = classes_->count_virtual_bases(info, steps_left_);
    if (count && *count == 0) return false;
    const Layout* own = own_layout(&info, info.type);
    if (own == nullptr) return true;
    const std::vector<Subobject> bases = subobjects(info, *own);
    return std::any_of(bases.begin(), bases.end(), [](const Subobject& base) { return base.is_virtual && base.offset == 0; });
}

std::vector<FrontWord> TableReader::make_front(const Layout& layout, std::size_t part, const std::vector<Subobject>& bases) const {
    const Bounds& bounds = layout.parts[part];
    const std::int64_t word = image_->file().word_size();
    std::vector<FrontWord> front;
    if (bounds.slots < 2) return front;

    // The virtual base classes of the class itself and of all base classes that start at the same place.
    std::map<std::size_t, std::string> base_at;
    const auto note = [&](const ClassInfo& info) {
        for (const BaseClass& base : info.bases) {
            if (!base.is_virtual || base.offset > -3 * word || base.offset % word != 0) continue;
            const std::int64_t index = static_cast<std::int64_t>(bounds.slots) + base.offset / word;
            if (index >= static_cast<std::int64_t>(bounds.start)) base_at.emplace(static_cast<std::size_t>(index), base.type);
        }
    };
    const ClassInfo* owner = part == 0 ? layout.info : nullptr;
    if (part > 0) {
        if (const Subobject* base = owner_of_part(bases, bounds.offset, *symbols_)) owner = base->info;
    }
    if (owner != nullptr) note(*owner);
    // The offsets of the virtual base classes stand behind the ones for calls, next to the two fixed words. But if one of
    // the classes has a virtual base class at its start, the offsets for calls through that one are closer.
    bool in_order = owner != nullptr && !may_start_with_virtual_base(*owner);
    for (const Subobject& base : bases) {
        if (base.offset != bounds.offset) continue;
        if (base.info != nullptr) note(*base.info);
        in_order = in_order && base.info != nullptr && !may_start_with_virtual_base(*base.info);
    }
    std::optional<std::size_t> base_offsets;
    if (owner != nullptr) base_offsets = classes_->count_virtual_bases(*owner, steps_left_);
    const bool all_found = base_offsets && base_at.size() == *base_offsets;

    for (std::size_t i = bounds.start; i < bounds.slots; ++i) {
        FrontWord entry;
        entry.word = layout.words[i];
        entry.distance = (static_cast<std::int64_t>(i) - static_cast<std::int64_t>(bounds.slots)) * word;
        entry.value = as_signed(entry.word);
        const std::size_t from_slots = bounds.slots - i;
        if (from_slots == 1) {
            entry.kind = FrontWord::Kind::type_information;
        } else if (from_slots == 2) {
            entry.kind = FrontWord::Kind::distance_to_start;
        } else if (const auto base = base_at.find(i); base != base_at.end()) {
            entry.kind = FrontWord::Kind::base_offset;
            entry.base_type = base->second;
        } else if (all_found || (base_offsets && in_order)) {
            const bool is_base = !all_found && from_slots - 2 <= *base_offsets;
            entry.kind = is_base ? FrontWord::Kind::base_offset : FrontWord::Kind::call_offset;
        }
        front.push_back(std::move(entry));
    }
    return front;
}

VirtualTable TableReader::make_table(const Symbol& symbol, VirtualTable::Kind kind, const Layout& layout, const Options& options) const {
    VirtualTable table;
    table.kind = kind;
    table.symbol = &symbol;
    table.place = image_->place_of(symbol);
    table.size = layout.size;
    table.remarks = layout.remarks;

    std::vector<Subobject> bases;
    const bool simple = layout.info == nullptr || layout.info->bases.empty();
    if (!simple) bases = subobjects(*layout.info, layout);
    std::vector<std::string_view> types;  // classes that the functions probably belong to
    const std::string_view name = without_version(symbol.name);
    if (kind == VirtualTable::Kind::table) types.push_back(name.substr(4));
    if (kind == VirtualTable::Kind::construction && layout.info != nullptr) types.push_back(layout.info->type);
    for (const Subobject& base : bases) {
        if (types.size() >= 64) break;
        if (!base.type.empty()) types.push_back(base.type);
    }

    for (std::size_t k = 0; k < layout.parts.size(); ++k) {
        const Bounds& bounds = layout.parts[k];
        TablePart part;
        part.offset = bounds.offset;
        if (k > 0) {
            if (const Subobject* owner = owner_of_part(bases, bounds.offset, *symbols_); owner != nullptr && !owner->type.empty()) {
                part.has_base = true;
                part.base_type = std::string(owner->type);
            }
        }
        if (kind != VirtualTable::Kind::pointers) part.front = make_front(layout, k, bases);
        part.rows.reserve(bounds.end - bounds.slots);
        bool after_complete_destructor = false;
        for (std::size_t i = bounds.slots; i < bounds.end; ++i) {
            Row row = make_row(layout.words[i], types, after_complete_destructor, options.aliases);
            if (kind == VirtualTable::Kind::pointers && row.symbol == nullptr && row.place) {
                if (const Symbol* table_symbol = symbols_->covering(*row.place)) {
                    row.kind = Row::Kind::function;
                    row.symbol = table_symbol;
                    row.addend = row.place->offset - image_->place_of(*table_symbol).offset;
                }
            }
            after_complete_destructor = row.symbol != nullptr && destructor_ending(row.symbol->name) == DestructorKind::complete;
            part.rows.push_back(std::move(row));
        }
        table.parts.push_back(std::move(part));
    }
    return table;
}

/// Link-time optimization adds local names such as `_ZTV3Car.localalias` for the same table.
bool TableReader::is_second_name(const Symbol& symbol) const {
    const std::string_view name = without_version(symbol.name);
    const std::size_t point = name.find('.');
    if (point == std::string_view::npos || !symbol.defined()) return false;
    const Symbol* main = symbols_->find(name.substr(0, point));
    return main != nullptr && main->defined() && image_->place_of(*main) == image_->place_of(symbol);
}

TableReader::Result TableReader::read(const Options& options) const {
    Result result;
    std::set<std::string_view> elsewhere, without_data;
    std::uint64_t total = 0;
    for (const Symbol* symbol : symbols_->all()) {
        if (!starts_with(symbol->name, "_ZT") || symbol->name.size() < 5) continue;
        const char letter = symbol->name[3];
        if (letter != 'V' && !(options.all && (letter == 'C' || letter == 'T'))) continue;
        if (is_second_name(*symbol)) continue;
        switch (presence(*symbol)) {
            case Presence::elsewhere:
                if (elsewhere.insert(without_version(symbol->name)).second) result.elsewhere.push_back(symbol);
                continue;
            case Presence::without_data:
                if (without_data.insert(without_version(symbol->name)).second) result.without_data.push_back(symbol);
                continue;
            case Presence::here: break;
        }
        total += std::min(symbol->size, image_->data_behind(image_->place_of(*symbol)));
        check_total_size(total);
        const VirtualTable::Kind kind = letter == 'V'   ? VirtualTable::Kind::table
                                        : letter == 'C' ? VirtualTable::Kind::construction
                                                        : VirtualTable::Kind::pointers;
        std::string problem;
        try {
            if (const auto layout = read_layout(*symbol, problem)) {
                result.tables.push_back(make_table(*symbol, kind, *layout, options));
                if (symbol->size == 0) total += layout->size;
            }
        } catch (const DamagedFile& error) {
            if (is_too_much(layout_bytes_)) throw;
            problem = printable(without_version(symbol->name)) + ": " + error.what();
        }
        if (!problem.empty()) result.problems.push_back(problem);
    }
    return result;
}

}  // namespace abidump
