#include "symbol_index.h"

#include <algorithm>
#include <tuple>

#include "elf_numbers.h"
#include "machine.h"
#include "text.h"

namespace abidump {
namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }

/// Skips `h <number> _` or `v <number> _ <number> _`, the distances in the name of a thunk.
bool skip_call_offset(std::string_view& text) {
    if (text.empty()) return false;
    const int numbers = text[0] == 'h' ? 1 : text[0] == 'v' ? 2 : 0;
    if (numbers == 0) return false;
    text.remove_prefix(1);
    for (int i = 0; i < numbers; ++i) {
        if (!text.empty() && text[0] == 'n') text.remove_prefix(1);
        while (!text.empty() && is_digit(text[0])) text.remove_prefix(1);
        if (text.empty() || text[0] != '_') return false;
        text.remove_prefix(1);
    }
    return true;
}

/// Removes `N` and the letters for const, volatile, restrict and the reference qualifiers in front of a nested name.
std::string_view inside_nested_name(std::string_view encoding) {
    if (encoding.empty() || encoding[0] != 'N') return {};
    encoding.remove_prefix(1);
    while (!encoding.empty() && std::string_view("rVKRO").find(encoding[0]) != std::string_view::npos) {
        encoding.remove_prefix(1);
    }
    return encoding;
}

/// The type `N2ns3CarE` and its function `_ZN2ns3Car4openEib` share the text between `N` and `E`.
std::string_view inside_class_name(std::string_view type) {
    return starts_with(type, "N") && ends_with(type, "E") ? type.substr(1, type.size() - 2) : type;
}

int type_rank(const Symbol& symbol) {
    if (symbol.is_code()) return 0;
    return symbol.type == elf::stt_notype ? 1 : 2;  // functions written in assembler often have no type
}

int binding_rank(const Symbol& symbol) {
    if (symbol.binding == elf::stb_local) return 2;
    return symbol.binding == elf::stb_weak ? 1 : 0;
}

/// If several symbols have one address, the first in this order is shown: the marks for pure virtual and deleted
/// functions; functions before other symbols; C++ names before others; no base-object destructors, because they
/// never stand in a virtual table; global before weak before local; the shorter name; the alphabet.
auto order_of_preference(const Symbol& symbol) {
    const std::string_view name = without_version(symbol.name);
    const bool mark = name == "__cxa_pure_virtual" || name == "__cxa_deleted_virtual";
    return std::make_tuple(!mark, type_rank(symbol), !starts_with(name, "_Z"), destructor_ending(name) == DestructorKind::base,
                           binding_rank(symbol), symbol.name.size(), symbol.name);
}

}  // namespace

DestructorKind destructor_ending(std::string_view mangled) {
    if (!starts_with(mangled, "_Z")) return DestructorKind::none;
    // The optimizer marks copies of a function behind a point: `_ZN3CarD2Ev.part.0`.
    mangled = mangled.substr(0, mangled.find_first_of(".@"));
    if (mangled.size() < 6 || !ends_with(mangled, "Ev")) return DestructorKind::none;
    if (mangled[mangled.size() - 4] != 'D') return DestructorKind::none;
    switch (mangled[mangled.size() - 3]) {
        case '0': return DestructorKind::deleting;
        case '1': return DestructorKind::complete;
        case '2': return DestructorKind::base;
        default: return DestructorKind::none;
    }
}

std::string_view encoding_without_thunk(std::string_view mangled) {
    if (!starts_with(mangled, "_Z")) return {};
    std::string_view encoding = mangled.substr(2);
    if (encoding.size() < 2 || encoding[0] != 'T') return encoding;
    std::string_view rest = encoding.substr(1);
    if (rest[0] == 'c') {  // a thunk that also converts the returned pointer has two distances
        rest.remove_prefix(1);
        return skip_call_offset(rest) && skip_call_offset(rest) ? rest : encoding;
    }
    return skip_call_offset(rest) ? rest : encoding;
}

MemberSignature member_signature(std::string_view mangled) {
    const std::string_view encoding = encoding_without_thunk(mangled);
    const std::string_view members = inside_nested_name(encoding);
    if (members.empty()) return {};
    MemberSignature signature;
    signature.qualifiers = encoding.substr(1, encoding.size() - members.size() - 1);

    std::size_t at = 0;
    const auto skip_name = [&] {  // `3Car`
        std::size_t length = 0;
        while (at < members.size() && is_digit(members[at]) && length < members.size()) {
            length = length * 10 + static_cast<std::size_t>(members[at++] - '0');
        }
        at = length < members.size() - at ? at + length : members.size();
    };
    std::size_t last = members.size();  // where the last component begins
    while (at < members.size() && members[at] != 'E') {
        const char c = members[at];
        const char next = at + 1 < members.size() ? members[at + 1] : '\0';
        if (c == 'B' && is_digit(next)) {  // an ABI tag belongs to the component in front of it
            ++at;
            skip_name();
            continue;
        }
        last = at;
        if (is_digit(c)) {
            skip_name();
        } else if (c == 'S' && next >= 'a' && next <= 'z') {  // `St` for the namespace std and its relatives
            at += 2;
        } else if (c == 'S') {
            at = std::min(members.find('_', at), members.size() - 1) + 1;
        } else if (c >= 'a' && c <= 'z' && next >= 'a' && next <= 'z' && members.substr(at, 2) != "cv" && members.substr(at, 2) != "li") {
            at += 2;  // an operator
        } else {
            return {};
        }
    }
    if (at >= members.size() || last >= at) return {};
    // A number such as `S0_` refers to an earlier part of the name, often the class. The same function of another class
    // is written with other numbers.
    for (std::size_t i = at; i + 1 < members.size(); ++i) {
        const char next = members[i + 1];
        if (members[i] == 'S' && (next == '_' || is_digit(next) || (next >= 'A' && next <= 'Z'))) return {};
    }
    signature.name_and_parameters = members.substr(last);
    return signature;
}

bool same_function(std::string_view a, std::string_view b) {
    const auto function = [](std::string_view name) {
        const DestructorKind kind = destructor_ending(name);
        name = encoding_without_thunk(name.substr(0, name.find_first_of(".@")));
        return std::make_pair(kind == DestructorKind::none ? name : name.substr(0, name.size() - 3), kind != DestructorKind::none);
    };
    return function(a) == function(b);
}

bool is_member_of(std::string_view mangled, std::string_view class_type) {
    const std::string_view inside = inside_class_name(class_type);
    return !inside.empty() && starts_with(inside_nested_name(encoding_without_thunk(mangled)), inside);
}

SymbolIndex::SymbolIndex(const LoadedImage& image) {
    const ElfFile& file = image.file();
    std::vector<Entry> entries;
    for (const SymbolTable* table : {file.full_symbols(), file.dynamic_symbols()}) {
        if (table == nullptr) continue;
        for (const Symbol& symbol : table->symbols) {
            if (symbol.name.empty() || symbol.type == elf::stt_section || symbol.type == elf::stt_file ||
                symbol.type == elf::stt_tls || is_mapping_mark(file.machine(), symbol.name)) {
                continue;
            }
            const std::string_view name = without_version(symbol.name);
            const auto [known, is_new] = by_name_.emplace(name, &symbol);
            // Most symbols of the dynamic table are in the full one as well.
            const bool repeated = !is_new && table == file.dynamic_symbols() && known->second->defined() == symbol.defined() &&
                                  known->second->value == symbol.value;
            if (!is_new && !known->second->defined() && symbol.defined()) known->second = &symbol;
            if (repeated) continue;
            all_.push_back(&symbol);

            // A program with a fixed address may give an imported function the address of the code that jumps to it.
            const bool stands_for_import = !symbol.defined() && !file.is_object() && symbol.value != 0;
            const bool has_place = symbol.home == Symbol::Home::section || stands_for_import ||
                                   (!file.is_object() && symbol.home == Symbol::Home::other);
            if (has_place) entries.push_back({image.place_of(symbol), &symbol});
        }
    }

    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (a.place != b.place) return a.place < b.place;
        return order_of_preference(*a.symbol) < order_of_preference(*b.symbol);
    });
    places_.reserve(entries.size());
    symbols_.reserve(entries.size());
    for (const Entry& entry : entries) {
        places_.push_back(entry.place);
        symbols_.push_back(entry.symbol);
        const std::string_view key = inside_nested_name(encoding_without_thunk(without_version(entry.symbol->name)));
        if (!key.empty() && entry.symbol->is_code()) members_.push_back({entry.place, key, entry.symbol});
    }
    std::stable_sort(members_.begin(), members_.end(),
                     [](const Member& a, const Member& b) { return std::tie(a.place, a.key) < std::tie(b.place, b.key); });
}

SymbolIndex::Range SymbolIndex::at(Place place) const {
    const auto found = std::equal_range(places_.begin(), places_.end(), place);
    const Symbol* const* base = symbols_.data();
    return {base + (found.first - places_.begin()), base + (found.second - places_.begin())};
}

const Symbol* SymbolIndex::member_at(Place place, std::string_view class_type) const {
    class_type = inside_class_name(class_type);
    if (class_type.empty()) return nullptr;
    auto member = std::lower_bound(members_.begin(), members_.end(), std::tie(place, class_type),
                                   [](const Member& a, const auto& wanted) { return std::tie(a.place, a.key) < wanted; });
    // The first one in the alphabet, but the destructor for base objects only if there is nothing else. A few steps are
    // enough for that; a file could have thousands of names here to make the search slow.
    const Symbol* first = nullptr;
    for (int steps = 0; steps < 8 && member != members_.end(); ++steps, ++member) {
        if (member->place != place || !starts_with(member->key, class_type)) break;
        if (destructor_ending(member->symbol->name) != DestructorKind::base) return member->symbol;
        if (first == nullptr) first = member->symbol;
    }
    return first;
}

const Symbol* SymbolIndex::covering(Place place) const {
    const auto behind = std::upper_bound(places_.begin(), places_.end(), place);
    if (behind == places_.begin()) return nullptr;
    const Place start = *(behind - 1);
    const Symbol* symbol = *at(start).begin();
    return start.section == place.section && place.offset - start.offset < symbol->size ? symbol : nullptr;
}

std::optional<std::uint64_t> SymbolIndex::next_position(Place place) const {
    const auto next = std::upper_bound(places_.begin(), places_.end(), place);
    if (next == places_.end() || next->section != place.section) return std::nullopt;
    return next->offset;
}

const Symbol* SymbolIndex::find(std::string_view name) const {
    const auto found = by_name_.find(name);
    return found == by_name_.end() ? nullptr : found->second;
}

}  // namespace abidump
