#include "comparison.h"

#include <algorithm>
#include <set>

#include "binary.h"
#include "elf_numbers.h"
#include "exports.h"
#include "machine.h"
#include "name_notes.h"
#include "text.h"

namespace abidump {
namespace {

/// Marks that some linkers put into the dynamic table and others do not.
bool is_linker_mark(std::string_view name) {
    static const std::set<std::string_view> marks = {
        "_init", "_fini", "_edata", "_end", "__bss_start",
        "__bss_start__", "__bss_end__", "_bss_end__", "__end__",                              // ARM
        "__global_pointer$", "__SDATA_BEGIN__", "__DATA_BEGIN__", "__BSS_END__"};             // RISC-V
    return marks.count(name) != 0;
}

/// The size of these objects follows from the class, whose changes are reported in detail.
bool describes_class(std::string_view name) {
    for (const std::string_view prefix : {"_ZTV", "_ZTT", "_ZTC", "_ZTI", "_ZTS", "_ZGV"}) {
        if (starts_with(name, prefix)) return true;
    }
    return false;
}

/// Classes in unnamed namespaces and in static functions are private to one source file, and several of them can have the same
/// name.
bool is_private(std::string_view type) { return type.find("_GLOBAL__N_") != std::string_view::npos || starts_with(type, "ZL"); }

const char* kind_of(const Symbol& symbol) {
    if (symbol.is_code()) return "function";
    if (symbol.type == elf::stt_object || symbol.type == elf::stt_common) return "object";
    return symbol.type == elf::stt_tls ? "thread-local" : "other";
}

/// The same text for all functions that can override each other.
std::string signature_of_function(std::string_view mangled, const ShownNames& names) {
    // Every class has its own name for the destructor, but it is the same function for a call.
    const DestructorKind destructor = names.destructor(mangled);
    if (destructor != DestructorKind::none) return destructor == DestructorKind::deleting ? "~ [deleting]" : "~ [complete]";
    if (names.book().status(mangled) != NameStatus::readable) return std::string(mangled);
    return std::string(signature_of(names.book().readable(mangled)));
}

LibrarySurface::Slot make_slot(const Row& row, const ShownNames& names) {
    LibrarySurface::Slot slot;
    switch (row.kind) {
        case Row::Kind::pure_virtual:
            slot.text = "(pure virtual)";
            slot.pure = true;
            return slot;
        case Row::Kind::deleted_virtual:
            slot.text = slot.signature = "(deleted virtual)";
            return slot;
        case Row::Kind::empty: slot.text = "(null)"; return slot;
        case Row::Kind::number:
        case Row::Kind::unnamed: slot.text = "a function without a symbol"; return slot;
        case Row::Kind::function: break;
    }
    const std::string_view mangled = without_version(row.symbol->name);
    slot.text = names.shown(mangled);
    const DestructorKind destructor = names.destructor(mangled);
    if (destructor != DestructorKind::none) slot.text += destructor == DestructorKind::deleting ? " [deleting]" : " [complete]";
    slot.signature = signature_of_function(mangled, names);
    if (!row.shares_address) return slot;
    slot.others_complete = row.aliases.size() < max_alias_names;
    for (const Symbol* other : row.aliases) {
        if (other->is_code()) slot.others.push_back(signature_of_function(without_version(other->name), names));
    }
    return slot;
}

bool may_be(const LibrarySurface::Slot& slot, const std::string& signature) {
    return !slot.others_complete || slot.signature == signature || std::find(slot.others.begin(), slot.others.end(), signature) != slot.others.end();
}

/// Whether both slots can hold functions that override each other.
bool may_be_same(const LibrarySurface::Slot& a, const LibrarySurface::Slot& b) {
    return may_be(a, b.signature) || may_be(b, a.signature) ||
           std::any_of(b.others.begin(), b.others.end(), [&](const std::string& signature) { return may_be(a, signature); });
}

std::string slots_text(std::size_t count) { return counted(count, "slot", "slots"); }

std::string base_list(const std::vector<LibrarySurface::Base>& bases) {
    if (bases.empty()) return "none";
    std::string text;
    for (const LibrarySurface::Base& base : bases) {
        if (!text.empty()) text += ", ";
        if (base.is_virtual) text += "virtual ";
        text += base.name + (base.offset ? " (offset " + std::to_string(*base.offset) : " (offset not known");
        text += base.is_public ? ")" : ", not public)";
    }
    return text;
}

bool same_bases(const std::vector<LibrarySurface::Base>& a, const std::vector<LibrarySurface::Base>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const LibrarySurface::Base& x, const LibrarySurface::Base& y) {
        const bool same_offset = !x.offset || !y.offset || *x.offset == *y.offset;
        return x.name == y.name && x.is_virtual == y.is_virtual && x.is_public == y.is_public && same_offset;
    });
}

class Comparison {
public:
    std::vector<Difference> differences;

    void compare_symbols(const LibrarySurface& before, const LibrarySurface& after);
    void compare_classes(const LibrarySurface& before, const LibrarySurface& after);
    void compare_tables(const LibrarySurface& before, const LibrarySurface& after);

private:
    using Part = LibrarySurface::Part;
    using Slot = LibrarySurface::Slot;

    void add(bool breaking, const char* kind, const std::string& text) {
        differences.push_back({breaking, kind, subject_, mangled_, prefix_ + text + suffix_});
    }
    void compare_parts(const std::vector<Part>& before, const std::vector<Part>& after);
    void compare_slots(const std::vector<Slot>& before, const std::vector<Slot>& after);

    std::string subject_, mangled_, prefix_, suffix_;
    std::set<std::string> changed_classes_;  // their base classes are reported already
};

void Comparison::compare_symbols(const LibrarySurface& before, const LibrarySurface& after) {
    prefix_.clear();
    suffix_.clear();
    for (const auto& [name, symbol] : before.symbols) {
        subject_ = symbol.name;
        mangled_ = name;
        const auto found = after.symbols.find(name);
        if (found == after.symbols.end()) {
            if (symbol.is_weak) {
                add(true, "weak symbol gone", "is not exported any more; it was weak, so programs may have a copy of their own");
            } else {
                add(true, "symbol gone", "is not exported any more");
            }
            continue;
        }
        const LibrarySurface::ExportedSymbol& now = found->second;
        if (now.kind != symbol.kind) {
            add(true, "symbol kind", "was exported as " + symbol.kind + " and is now of the kind " + now.kind);
        } else if (symbol.kind != "function" && !describes_class(name) && symbol.size != now.size && symbol.size != 0 && now.size != 0) {
            add(true, "object size", "has " + counted(now.size, "byte", "bytes") + " instead of " + std::to_string(symbol.size));
        }
    }
    for (const auto& [name, symbol] : after.symbols) {
        if (before.symbols.count(name) != 0) continue;
        subject_ = symbol.name;
        mangled_ = name;
        add(false, "new symbol", "is new");
    }
}

void Comparison::compare_classes(const LibrarySurface& before, const LibrarySurface& after) {
    prefix_.clear();
    suffix_.clear();
    for (const auto& [type, old_class] : before.classes) {
        const auto found = after.classes.find(type);
        if (found == after.classes.end() || same_bases(old_class.bases, found->second.bases)) continue;
        subject_ = old_class.name;
        mangled_ = "_ZTI" + type;
        add(true, "base classes", "has other base classes: " + base_list(found->second.bases) + "; before: " + base_list(old_class.bases));
        changed_classes_.insert(type);
    }
}

void Comparison::compare_tables(const LibrarySurface& before, const LibrarySurface& after) {
    for (const auto& [type, old_table] : before.tables) {
        subject_ = old_table.class_name;
        mangled_ = "_ZTV" + type;
        prefix_.clear();
        suffix_ = old_table.exported ? "" : " (the table is not exported)";
        const auto found = after.tables.find(type);
        if (found != after.tables.end()) {
            compare_parts(old_table.parts, found->second.parts);
        } else if (!old_table.exported) {  // otherwise its symbol is reported
            add(false, "table gone", "has no virtual table in the new file");
        }
    }
    prefix_.clear();
    suffix_ = " (the table is not exported)";
    for (const auto& [type, new_table] : after.tables) {
        if (new_table.exported || before.tables.count(type) != 0) continue;
        subject_ = new_table.class_name;
        mangled_ = "_ZTV" + type;
        add(false, "new table", "has a virtual table only in the new file");
    }
}

void Comparison::compare_parts(const std::vector<Part>& before, const std::vector<Part>& after) {
    // Parts belong together if they are for the same base class; without names the order has to do.
    std::vector<bool> used(after.size());
    const auto partner = [&](std::size_t index) -> const Part* {
        const auto take = [&](std::size_t i) {
            used[i] = true;
            return &after[i];
        };
        if (index == 0) return after.empty() ? nullptr : take(0);
        for (std::size_t i = 1; i < after.size(); ++i) {
            if (!used[i] && !before[index].base.empty() && after[i].base == before[index].base) return take(i);
        }
        const bool unnamed = index < after.size() && !used[index] && (before[index].base.empty() || after[index].base.empty());
        return unnamed ? take(index) : nullptr;
    };
    const auto title = [](const Part& part) {
        return part.base.empty() ? "the part " + std::to_string(part.offset) + " bytes behind the start" : "the part for " + part.base;
    };
    const std::string type = mangled_.substr(4);
    for (std::size_t i = 0; i < before.size(); ++i) {
        const Part* now = partner(i);
        prefix_.clear();
        if (now == nullptr) {
            add(true, "part gone", title(before[i]) + " is gone from the table");
            continue;
        }
        if (now->offset != before[i].offset && changed_classes_.count(type) == 0) {
            add(true, "part moved", title(before[i]) + " starts at byte " + std::to_string(now->offset) + " of the object instead of byte " +
                                        std::to_string(before[i].offset));
        }
        if (i > 0) prefix_ = "in " + title(before[i]) + ": ";
        compare_slots(before[i].slots, now->slots);
    }
    prefix_.clear();
    for (std::size_t i = 0; i < after.size(); ++i) {
        if (!used[i]) add(true, "new part", "the table has a new " + title(after[i]).substr(4));
    }
}

void Comparison::compare_slots(const std::vector<Slot>& before, const std::vector<Slot>& after) {
    // Where the functions are now. The same signature can stand in several slots if the return types differ.
    std::map<std::string_view, std::vector<std::size_t>> places;
    for (std::size_t i = 0; i < after.size(); ++i) {
        if (after[i].signature.empty()) continue;
        places[after[i].signature].push_back(i);
        for (const std::string& other : after[i].others) {
            if (other != after[i].signature) places[other].push_back(i);
        }
    }
    std::vector<bool> known(after.size());  // slots of the new table that belong to a slot of the old one
    std::map<std::string_view, std::size_t> seen;
    const auto slot = [](std::size_t i) { return "slot " + std::to_string(i); };
    for (std::size_t i = 0; i < before.size(); ++i) {
        const Slot& old_slot = before[i];
        const Slot* now = i < after.size() ? &after[i] : nullptr;
        if (old_slot.signature.empty()) {
            // Nobody knows the name of what was here, so only its place can be compared.
            if (now == nullptr) continue;
            known[i] = true;
            if (old_slot.text != now->text) add(false, "implementation", slot(i) + " was " + old_slot.text + " and is now " + now->text);
            continue;
        }
        const std::size_t occurrence = seen[old_slot.signature]++;
        if (now != nullptr && !now->signature.empty() && may_be_same(old_slot, *now)) {
            known[i] = true;
            const bool certain = old_slot.others.empty() && now->others.empty();
            if (certain && old_slot.text != now->text) add(false, "implementation", slot(i) + " is now " + now->text + " instead of " + old_slot.text);
            continue;
        }
        const auto found = places.find(old_slot.signature);
        if (found != places.end() && occurrence < found->second.size()) {
            const std::size_t place = found->second[occurrence];
            known[place] = true;
            add(true, "slot moved", old_slot.text + " moved from slot " + std::to_string(i) + " to " + slot(place));
        } else if (now != nullptr && now->pure) {
            known[i] = true;
            add(true, "function gone", old_slot.text + " in " + slot(i) + " is now pure virtual");
        } else if (now != nullptr && now->signature.empty()) {
            known[i] = true;
            add(false, "implementation", slot(i) + " was " + old_slot.text + " and is now " + now->text);
        } else {
            add(true, "function gone", old_slot.text + " is gone; it was in " + slot(i));
        }
    }
    if (after.size() < before.size()) {
        add(true, "table shorter", "the table has only " + slots_text(after.size()) + " instead of " + std::to_string(before.size()));
    }
    for (std::size_t i = 0; i < after.size(); ++i) {
        if (known[i]) continue;
        const std::string text = "new virtual function in " + slot(i) + ": " + after[i].text;
        if (i < before.size()) {
            add(false, "new function", text);
        } else {
            add(false, "new function", text + "; classes derived from " + subject_ + " in other programs must be compiled again");
        }
    }
}

}  // namespace

void LibrarySurface::add(const ElfFile& file, bool readable) {
    machine = machine_name(file.machine()) + (file.word_size() == 8 ? ", 64 bit" : ", 32 bit") +
              (file.byte_order() == ByteOrder::little ? ", little-endian" : ", big-endian");
    const Binary binary(file);
    const ExportList exports(file);
    TableReader::Options wanted;
    wanted.aliases = true;
    const TableReader::Result read = binary.tables.read(wanted);

    ShownNames names(readable);
    std::vector<std::string> types;
    const std::vector<Symbol> none;
    const SymbolTable* table = file.is_object() ? file.full_symbols() : file.dynamic_symbols();
    const std::vector<Symbol>& candidates = table != nullptr ? table->symbols : none;
    for (const Symbol& symbol : candidates) {
        if (exports.contains(symbol)) names.want(symbol.name);
    }
    for (const VirtualTable& virtual_table : read.tables) {
        names.want(virtual_table.symbol->name);
        for (const TablePart& part : virtual_table.parts) {
            types.push_back("_ZTI" + part.base_type);
            for (const Row& row : part.rows) {
                if (row.symbol != nullptr) names.want(row.symbol->name);
                if (!row.shares_address) continue;
                for (const Symbol* other : row.aliases) names.want(other->name);
            }
        }
    }
    for (const ClassInfo& info : binary.classes.classes()) {
        types.push_back("_ZTI" + info.type);
        for (const BaseClass& base : info.bases) types.push_back("_ZTI" + base.type);
    }
    for (const std::string& type : types) {
        if (type.size() > 4) names.want(type);
    }
    names.resolve();
    TextBudget budget(file);
    for (const std::string& type : types) budget.spend(names.cost(type));

    for (const Symbol& symbol : candidates) {
        const std::string_view name = without_version(symbol.name);
        if (!exports.contains(symbol) || is_linker_mark(name)) continue;
        symbols.emplace(std::string(name), ExportedSymbol{names.shown(name), kind_of(symbol), symbol.size, symbol.binding == elf::stb_weak});
    }
    for (const VirtualTable& virtual_table : read.tables) {
        const std::string_view name = without_version(virtual_table.symbol->name);
        if (is_private(name.substr(4))) continue;
        Table entry;
        entry.class_name = names.class_of(name);
        entry.exported = exports.contains(*virtual_table.symbol);
        for (const TablePart& part : virtual_table.parts) {
            Part copy;
            if (part.has_base) copy.base = names.class_of("_ZTI" + part.base_type);
            copy.offset = part.offset;
            for (const Row& row : part.rows) {
                if (row.symbol != nullptr) budget.spend(names.cost(row.symbol->name));
                for (std::size_t i = 0; row.shares_address && i < row.aliases.size(); ++i) {
                    budget.spend(sizeof(std::string) + names.cost(row.aliases[i]->name));
                }
                copy.slots.push_back(make_slot(row, names));
            }
            entry.parts.push_back(std::move(copy));
        }
        tables.emplace(std::string(name.substr(4)), std::move(entry));
    }
    for (const ClassInfo& info : binary.classes.classes()) {
        if (is_private(info.type)) continue;
        Class entry;
        entry.name = names.class_of("_ZTI" + info.type);
        for (const BaseClass& base : info.bases) {
            Base copy;
            copy.name = base.type.empty() ? "(unknown class)" : names.class_of("_ZTI" + base.type);
            copy.is_virtual = base.is_virtual;
            copy.is_public = base.is_public;
            copy.offset = base.is_virtual ? binary.tables.virtual_base_offset(info, 0, base) : std::optional<std::int64_t>(base.offset);
            entry.bases.push_back(std::move(copy));
        }
        classes.emplace(info.type, std::move(entry));
    }

    damaged = add_file_notes(binary, notes) || damaged;
    for (const auto* problems : {&read.problems, &binary.classes.problems()}) {
        notes.insert(notes.end(), problems->begin(), problems->end());
        damaged = damaged || !problems->empty();
    }
    add_notes(names.book(), notes);
}

std::vector<Difference> compare(const LibrarySurface& old_library, const LibrarySurface& new_library) {
    Comparison comparison;
    comparison.compare_symbols(old_library, new_library);
    comparison.compare_classes(old_library, new_library);
    comparison.compare_tables(old_library, new_library);
    std::stable_sort(comparison.differences.begin(), comparison.differences.end(), [](const Difference& a, const Difference& b) {
        return a.breaking != b.breaking ? a.breaking : a.subject < b.subject;
    });
    return std::move(comparison.differences);
}

ReportResult report_differences(const LibrarySurface& old_library, const LibrarySurface& new_library, const std::string& old_title,
                                const std::string& new_title, const CompareOptions& options, const NameOptions& names,
                                const ReportTarget& target) {
    ReportResult result;
    NameFilter filter(names.filter);
    std::vector<Difference> differences;
    for (Difference& difference : compare(old_library, new_library)) {
        if (options.only_breaking && !difference.breaking) continue;
        if (filter.accepts(difference.subject, difference.mangled)) differences.push_back(std::move(difference));
    }
    filter.add_note(result.notes);
    result.found = !differences.empty();
    if (!result.found) {
        result.reason = std::string(options.only_breaking ? "no breaking difference" : "no difference") + "; the old version has " +
                               counted(old_library.symbols.size(), "exported symbol", "exported symbols") + ", " +
                               counted(old_library.tables.size(), "virtual table", "virtual tables") + " and " +
                               counted(old_library.classes.size(), "class", "classes") + " with type information";
    }

    if (target.json == nullptr) {
        for (const Difference& difference : differences) {
            *target.text << (difference.breaking ? "breaking: " : "information: ") << printable(difference.subject) << ": "
                         << printable(difference.text) << '\n';
        }
        return result;
    }
    JsonWriter& json = *target.json;
    json.begin_object();
    json.member("old", old_title);
    json.member("new", new_title);
    json.key("differences");
    json.begin_array();
    for (const Difference& difference : differences) {
        json.begin_object();
        json.member("breaking", difference.breaking);
        json.member("kind", difference.kind);
        json.member("subject", difference.subject);
        json.member("mangled", difference.mangled);
        json.member("text", difference.text);
        json.end_object();
    }
    json.end_array();
    json.end_object();
    return result;
}

}  // namespace abidump
