#include <algorithm>
#include <cstdlib>
#include <iomanip>

#include "binary.h"
#include "name_notes.h"
#include "report.h"
#include "text.h"

namespace abidump {
namespace {

const char* destructor_mark(DestructorKind kind) {
    switch (kind) {
        case DestructorKind::none: return "";
        case DestructorKind::deleting: return " [deleting]";
        // The slot is for complete objects. The symbol for base objects is only seen here if the two have one address and
        // the other name is missing.
        case DestructorKind::complete:
        case DestructorKind::base: return " [complete]";
    }
    return "";
}

std::string signed_text(std::int64_t value) { return (value < 0 ? "" : "+") + std::to_string(value); }

std::string row_text(const Binary& binary, const ShownNames& names, const Row& row, VirtualTable::Kind kind) {
    switch (row.kind) {
        case Row::Kind::pure_virtual: return "(pure virtual)";
        case Row::Kind::deleted_virtual: return "(deleted virtual)";
        case Row::Kind::empty: return "(null)";
        case Row::Kind::number: return hex(row.value) + " (not an address of this file)";
        case Row::Kind::unnamed: return binary.image.describe(*row.place) + " (no symbol)";
        case Row::Kind::function: break;
    }
    std::string text = printable(names.shown(row.symbol->name));
    if (kind == VirtualTable::Kind::pointers) {
        text += " + " + std::to_string(row.addend);
    } else {
        text += destructor_mark(names.destructor(row.symbol->name));
        if (row.addend != 0 && row.elsewhere) text += " + " + std::to_string(row.addend);
    }
    if (row.elsewhere) text += " (other library)";
    return text;
}

std::string aliases_text(const ShownNames& names, const Row& row) {
    if (row.aliases.empty()) return {};
    std::string text = "  (same address: ";
    for (std::size_t i = 0; i < row.aliases.size(); ++i) {
        const std::string_view mangled = row.aliases[i]->name;
        if (i > 0) text += ", ";
        text += printable(mangled);
        if (names.shown(mangled) != mangled) text += " = " + printable(names.shown(mangled));
    }
    return text + ")";
}

std::string front_text(const Binary& binary, const ShownNames& names, const FrontWord& word) {
    switch (word.kind) {
        case FrontWord::Kind::call_offset: return "offset for a call through a virtual base class: " + std::to_string(word.value);
        case FrontWord::Kind::either_offset:
            return "offset of a virtual base class or for a call through it: " + std::to_string(word.value);
        case FrontWord::Kind::base_offset:
            return "offset of the virtual base class" +
                   (word.base_type.empty() ? std::string() : " " + printable(names.class_of("_ZTI" + word.base_type))) + ": " +
                   std::to_string(word.value);
        case FrontWord::Kind::distance_to_start: return "distance to the start of the object: " + std::to_string(word.value);
        case FrontWord::Kind::type_information: break;
    }
    if (word.word.kind == Word::Kind::number && word.word.number == 0) return "type information: none (compiled without it)";
    std::string text = "type information: ";
    if (word.word.kind == Word::Kind::import) return text + printable(names.shown(word.word.symbol->name)) + " (other library)";
    if (word.word.kind != Word::Kind::address) return text + hex(word.word.number);
    if (const ClassInfo* info = binary.classes.at(word.word.place)) return text + printable(names.shown("_ZTI" + info->type));
    return text + binary.image.describe(word.word.place);
}

std::string bytes_text(std::int64_t bytes) {
    return bytes == 1 || bytes == -1 ? std::to_string(bytes) + " byte" : std::to_string(bytes) + " bytes";
}

const char* heading_of(VirtualTable::Kind kind) {
    switch (kind) {
        case VirtualTable::Kind::table: return "VTable for ";
        case VirtualTable::Kind::construction: return "Construction VTable for ";
        case VirtualTable::Kind::pointers: return "VTT for ";
    }
    return "";
}

void write_text(const Binary& binary, const ShownNames& names, const std::vector<VirtualTable>& tables,
                const std::vector<const Symbol*>& elsewhere, const TableOptions& options, const ReportTarget& target) {
    std::ostream& out = *target.text;
    if (!target.heading.empty() && (!tables.empty() || !elsewhere.empty())) out << target.heading << '\n';
    const std::int64_t word = binary.file.word_size();
    for (const VirtualTable& table : tables) {
        if (!out) return;
        out << heading_of(table.kind) << printable(names.class_of(table.symbol->name)) << ":\n";
        if (options.details) {
            out << "  Symbol " << printable(table.symbol->name) << " at " << hex(table.place.offset);
            if (const Section* section = binary.image.section_of(table.place)) out << " in " << printable(section->name);
            out << ", " << table.size << " bytes\n";
        }
        for (const std::string& remark : table.remarks) out << "  Remark: " << remark << '\n';
        for (std::size_t k = 0; k < table.parts.size(); ++k) {
            const TablePart& part = table.parts[k];
            if (k > 0) {
                out << "  Part ";
                if (part.has_base) out << "for " << printable(names.class_of("_ZTI" + part.base_type)) << ", ";
                out << bytes_text(part.offset) << " behind the start of the object:\n";
            }
            if (options.details) {
                for (const FrontWord& front : part.front) {
                    const std::string number = "[" + std::to_string(front.distance / word) + "]";
                    out << "    " << std::left << std::setw(6) << number << std::right << std::setw(6) << signed_text(front.distance)
                        << "  " << front_text(binary, names, front) << '\n';
                }
            }
            for (std::size_t i = 0; i < part.rows.size(); ++i) {
                const Row& row = part.rows[i];
                const std::string number = "[" + std::to_string(i) + "]";
                out << "    ";
                if (options.details) {
                    out << std::left << std::setw(6) << number << std::right << std::setw(6)
                        << signed_text(static_cast<std::int64_t>(i) * word) << "  " << std::left << std::setw(18)
                        << (row.place ? wide_hex(row.place->offset) : std::string("-")) << "  ";
                } else if (options.numbers) {
                    out << number << ' ';
                }
                out << row_text(binary, names, row, table.kind) << aliases_text(names, row) << '\n';
            }
        }
    }
    for (const Symbol* symbol : elsewhere) out << "VTable for " << printable(names.class_of(symbol->name)) << ": (other library)\n";
}

void write_symbol(JsonWriter& json, const ShownNames& names, std::string_view mangled) {
    json.member("name", names.shown(mangled));
    json.member("mangled", mangled);
}

void write_row(const Binary& binary, const ShownNames& names, const Row& row, std::size_t number, JsonWriter& json) {
    static const char* const kinds[] = {"function", "pure virtual", "deleted virtual", "no symbol", "null", "number"};
    json.begin_object();
    json.member("row", static_cast<std::uint64_t>(number));
    json.member("distance", static_cast<std::uint64_t>(number * binary.file.word_size()));
    json.member("kind", kinds[static_cast<int>(row.kind)]);
    json.key("address");
    if (row.place) {
        json.address(row.place->offset);
    } else {
        json.null();
    }
    if (binary.file.is_object() && row.place) {
        const Section* section = binary.image.section_of(*row.place);
        json.member("section", section != nullptr ? section->name : std::string_view());
    }
    if (row.kind == Row::Kind::number) {
        json.key("value");
        json.address(row.value);
    }
    if (row.symbol != nullptr) {
        write_symbol(json, names, row.symbol->name);
        const DestructorKind destructor = names.destructor(row.symbol->name);
        if (destructor != DestructorKind::none) {
            json.member("destructor", destructor == DestructorKind::deleting ? "deleting" : "complete");
        }
        if (row.addend != 0) json.member("addend", row.addend);
        json.member("other_library", row.elsewhere);
    }
    if (row.shares_address) json.member("shares_address", true);
    if (!row.aliases.empty()) {
        json.key("aliases");
        json.begin_array();
        for (const Symbol* alias : row.aliases) {
            json.begin_object();
            write_symbol(json, names, alias->name);
            json.end_object();
        }
        json.end_array();
    }
    json.end_object();
}

void write_json(const Binary& binary, const ShownNames& names, const std::vector<VirtualTable>& tables,
                const std::vector<const Symbol*>& elsewhere, const ReportTarget& target) {
    static const char* const table_kinds[] = {"vtable", "construction vtable", "vtt"};
    static const char* const front_kinds[] = {"call offset", "virtual base offset", "offset", "distance to start", "type information"};
    JsonWriter& json = *target.json;
    json.begin_object();
    json.member("file", target.title);
    json.member("format", binary.file.description());
    json.key("vtables");
    json.begin_array();
    for (const VirtualTable& table : tables) {
        json.begin_object();
        json.member("class", names.class_of(table.symbol->name));
        json.member("mangled", table.symbol->name);
        json.member("kind", table_kinds[static_cast<int>(table.kind)]);
        json.key("address");
        json.address(table.place.offset);
        const Section* section = binary.image.section_of(table.place);
        json.member("section", section != nullptr ? section->name : std::string_view());
        json.member("size", table.size);
        json.key("remarks");
        json.begin_array();
        for (const std::string& remark : table.remarks) json.text(remark);
        json.end_array();
        json.key("parts");
        json.begin_array();
        for (std::size_t k = 0; k < table.parts.size(); ++k) {
            const TablePart& part = table.parts[k];
            json.begin_object();
            json.member("offset", part.offset);
            json.key("base");
            if (part.has_base) {
                json.text(names.class_of("_ZTI" + part.base_type));
            } else {
                json.null();
            }
            json.key("front");
            json.begin_array();
            for (const FrontWord& front : part.front) {
                json.begin_object();
                json.member("distance", front.distance);
                json.member("kind", front_kinds[static_cast<int>(front.kind)]);
                if (front.kind == FrontWord::Kind::type_information) {
                    json.member("text", front_text(binary, names, front));
                } else {
                    json.member("value", front.value);
                }
                if (!front.base_type.empty()) json.member("base", names.class_of("_ZTI" + front.base_type));
                json.end_object();
            }
            json.end_array();
            json.key("rows");
            json.begin_array();
            for (std::size_t i = 0; i < part.rows.size(); ++i) write_row(binary, names, part.rows[i], i, json);
            json.end_array();
            json.end_object();
        }
        json.end_array();
        json.end_object();
    }
    json.end_array();
    json.key("other_libraries");
    json.begin_array();
    for (const Symbol* symbol : elsewhere) {
        json.begin_object();
        json.member("class", names.class_of(symbol->name));
        json.member("mangled", without_version(symbol->name));
        json.end_object();
    }
    json.end_array();
    json.end_object();
}

}  // namespace

ReportResult report_tables(const ElfFile& file, const TableOptions& options, const NameOptions& name_options, const ReportTarget& target) {
    const Binary binary(file);
    TableReader::Options wanted;
    wanted.all = options.all;
    wanted.aliases = options.aliases;
    TableReader::Result read = binary.tables.read(wanted);

    // The names of the classes come first, because the filter decides which other names are needed.
    ReportResult result;
    ShownNames names(name_options.readable);
    for (const VirtualTable& table : read.tables) names.want(table.symbol->name);
    for (const auto* list : {&read.elsewhere, &read.without_data}) {
        for (const Symbol* symbol : *list) names.want(symbol->name);
    }
    names.resolve();
    NameFilter filter(name_options.filter);
    const auto remove_unwanted = [&](auto& list, const auto& symbol_of) {
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [&](const auto& entry) { return !filter.accepts(names.class_of(symbol_of(entry)->name)); }),
                   list.end());
    };
    remove_unwanted(read.tables, [](const VirtualTable& table) { return table.symbol; });
    remove_unwanted(read.elsewhere, [](const Symbol* symbol) { return symbol; });
    remove_unwanted(read.without_data, [](const Symbol* symbol) { return symbol; });

    std::size_t shared = 0;
    std::vector<std::string> types;  // keeps the names alive that are put together here
    const auto want_type = [&](const std::string& type) {
        if (!type.empty()) types.push_back("_ZTI" + type);
    };
    for (const VirtualTable& table : read.tables) {
        for (const TablePart& part : table.parts) {
            want_type(part.base_type);
            for (const FrontWord& front : part.front) {
                want_type(front.base_type);
                if (front.word.kind == Word::Kind::import) names.want(front.word.symbol->name);
                const bool here = front.kind == FrontWord::Kind::type_information && front.word.kind == Word::Kind::address;
                const ClassInfo* info = here ? binary.classes.at(front.word.place) : nullptr;
                if (info != nullptr) want_type(info->type);
            }
            for (const Row& row : part.rows) {
                if (row.shares_address) ++shared;
                if (row.symbol != nullptr) names.want(row.symbol->name);
                for (const Symbol* alias : row.aliases) names.want(alias->name);
            }
        }
    }
    for (const std::string& type : types) names.want(type);
    names.resolve();
    TextBudget budget(file);
    for (const std::string& type : types) budget.spend(names.cost(type));
    for (const VirtualTable& table : read.tables) {
        for (const TablePart& part : table.parts) {
            for (const Row& row : part.rows) {
                if (row.symbol != nullptr) budget.spend(names.cost(row.symbol->name));
                for (const Symbol* alias : row.aliases) budget.spend(names.cost(alias->name));
            }
        }
    }

    result.damaged = add_file_notes(binary, result.notes);
    for (const std::string& problem : read.problems) result.notes.push_back(problem);
    if (!read.problems.empty()) result.damaged = true;
    if (!read.without_data.empty()) {
        result.notes.push_back(counted(read.without_data.size(), "virtual table is", "virtual tables are") +
                               " named in the file, but the contents are not in it (is it a file with debug information only?)");
    }
    if (shared != 0 && !options.aliases) {
        result.notes.push_back(counted(shared, "row shows", "rows show") +
                               " one of several functions with the same address (--aliases shows all of them)");
    }
    add_notes(names.book(), result.notes);
    filter.add_note(result.notes);
    if (!options.undefined && !read.elsewhere.empty()) {
        result.notes.push_back(counted(read.elsewhere.size(), "virtual table is", "virtual tables are") +
                               " used here but defined in another library (--undefined shows the names)");
        read.elsewhere.clear();
    }
    result.found = !read.tables.empty() || !read.elsewhere.empty();
    if (!result.found && !result.damaged && read.without_data.empty()) {
        result.reason = filter.active() ? "no virtual table of this file matches the filter" : missing_classes_note(binary, "virtual tables");
    }

    if (target.json != nullptr) {
        write_json(binary, names, read.tables, read.elsewhere, target);
    } else {
        write_text(binary, names, read.tables, read.elsewhere, options, target);
    }
    return result;
}

}  // namespace abidump
