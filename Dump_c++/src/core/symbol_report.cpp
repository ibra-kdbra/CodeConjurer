#include <algorithm>
#include <iomanip>

#include "elf_numbers.h"
#include "exports.h"
#include "loaded_image.h"
#include "machine.h"
#include "name_notes.h"
#include "report.h"
#include "text.h"

namespace abidump {
namespace {

const char* kind_text(const Symbol& symbol) {
    switch (symbol.type) {
        case elf::stt_func:
        case elf::stt_gnu_ifunc: return "function";
        case elf::stt_object:
        case elf::stt_common: return "object";
        case elf::stt_tls: return "thread-local";
        default: return "other";
    }
}

const char* binding_text(const Symbol& symbol) {
    switch (symbol.binding) {
        case elf::stb_local: return "local";
        case elf::stb_global: return "global";
        case elf::stb_weak: return "weak";
        case elf::stb_gnu_unique: return "unique";
        default: return "other";
    }
}

const char* visibility_text(const Symbol& symbol) {
    switch (symbol.visibility) {
        case elf::stv_internal: return "internal";
        case elf::stv_hidden: return "hidden";
        case elf::stv_protected: return "protected";
        default: return "default";
    }
}

std::string section_text(const ElfFile& file, const Symbol& symbol) {
    switch (symbol.home) {
        case Symbol::Home::undefined: return "undefined";
        case Symbol::Home::absolute: return "absolute";
        case Symbol::Home::common: return "common";
        case Symbol::Home::other: return "other";
        case Symbol::Home::section: break;
    }
    const std::vector<Section>& sections = file.sections();
    if (symbol.section < sections.size() && !sections[symbol.section].name.empty()) {
        return std::string(sections[symbol.section].name);
    }
    return "section " + std::to_string(symbol.section);
}

/// The address without the mark that ARM puts into the addresses of Thumb functions.
std::uint64_t shown_address(const ElfFile& file, const Symbol& symbol) {
    const bool marked = file.machine() == elf::em_arm && symbol.is_code();
    return marked ? symbol.value & ~std::uint64_t{1} : symbol.value;
}

/// Entries that only help tools and say nothing about the program.
bool is_auxiliary(const ElfFile& file, const Symbol& symbol) {
    if (symbol.name.empty() && !symbol.name_is_damaged) return true;
    if (symbol.type == elf::stt_section || symbol.type == elf::stt_file) return true;
    return is_mapping_mark(file.machine(), symbol.name);
}

struct Line {
    const Symbol* symbol;
    std::string name;
};

void sort_lines(std::vector<Line>& lines, SymbolOptions::Order order, const ElfFile& file) {
    const auto by = [&](const auto& key) {
        std::stable_sort(lines.begin(), lines.end(), [&](const Line& a, const Line& b) { return key(a) < key(b); });
    };
    switch (order) {
        case SymbolOptions::Order::file: break;
        case SymbolOptions::Order::address: by([&](const Line& line) { return shown_address(file, *line.symbol); }); break;
        case SymbolOptions::Order::name: by([](const Line& line) -> std::string_view { return line.name; }); break;
        case SymbolOptions::Order::size: by([](const Line& line) { return line.symbol->size; }); break;
    }
}

void write_text(const ElfFile& file, const std::vector<Line>& lines, const SymbolOptions& options, const ReportTarget& target) {
    std::ostream& out = *target.text;
    if (!lines.empty() && !target.heading.empty()) out << target.heading << '\n';
    std::size_t section_width = 9;
    if (options.details) {
        for (const Line& line : lines) section_width = std::max(section_width, printable(section_text(file, *line.symbol)).size());
        section_width = std::min<std::size_t>(section_width, 32);
    }
    for (const Line& line : lines) {
        if (!out) return;
        const Symbol& symbol = *line.symbol;
        out << wide_hex(shown_address(file, symbol)) << "    ";
        if (options.details) {
            out << std::right << std::setw(8) << symbol.size << "  " << std::left << std::setw(12) << kind_text(symbol) << "  "
                << std::setw(6) << binding_text(symbol) << "  " << std::setw(9) << visibility_text(symbol) << "  "
                << std::setw(static_cast<int>(section_width)) << printable(section_text(file, symbol)) << "  ";
        }
        if (options.show_mangled && line.name != symbol.name) {  // a name that is not mangled is written once
            out << (symbol.name_is_damaged ? "(damaged name)" : printable(symbol.name)) << "    ";
        }
        out << printable(line.name) << '\n';
    }
}

void write_json(const ElfFile& file, const std::vector<Line>& lines, bool is_dynamic, const ReportTarget& target) {
    JsonWriter& json = *target.json;
    json.begin_object();
    json.member("file", target.title);
    json.member("format", file.description());
    json.member("table", is_dynamic ? "dynamic" : "full");
    json.key("symbols");
    json.begin_array();
    for (const Line& line : lines) {
        const Symbol& symbol = *line.symbol;
        json.begin_object();
        json.key("address");
        json.address(shown_address(file, symbol));
        json.member("size", symbol.size);
        json.member("kind", kind_text(symbol));
        json.member("binding", binding_text(symbol));
        json.member("visibility", visibility_text(symbol));
        json.member("section", section_text(file, symbol));
        json.member("name", line.name);
        json.key("mangled");
        if (symbol.name_is_damaged) {
            json.null();
        } else {
            json.text(symbol.name);
        }
        json.end_object();
    }
    json.end_array();
    json.end_object();
}

}  // namespace

ReportResult report_symbols(const ElfFile& file, const SymbolOptions& options, const NameOptions& names, const ReportTarget& target) {
    ReportResult result;
    const SymbolTable* table = options.dynamic ? file.dynamic_symbols() : file.full_symbols();
    if (table == nullptr && !options.dynamic) {
        table = file.dynamic_symbols();
        if (table != nullptr) {
            result.notes.push_back(table->section == 0 ? "the file has no section headers; the symbols for the dynamic loader are shown"
                                                       : "the file has no full symbol table (it was removed with strip); the "
                                                         "symbols for the dynamic loader are shown");
        }
    }
    if (table == nullptr) {
        result.reason = options.dynamic                      ? "the file has no dynamic symbol table"
                               : file.sections().empty()            ? "the file has neither section headers nor symbols for the dynamic loader"
                                                                    : "the file has no symbol table; its names were removed";
    }

    static const std::vector<Symbol> nothing;
    const std::vector<Symbol>& symbols = table != nullptr ? table->symbols : nothing;
    const ExportList exports(file);
    std::vector<const Symbol*> chosen;
    NameBook book;
    bool compiled_later = false;
    for (const Symbol& symbol : symbols) {
        if (symbol.name == "__gnu_lto_slim") compiled_later = true;
        if (!options.all && is_auxiliary(file, symbol)) continue;
        if (options.only_defined && !symbol.defined()) continue;
        if (options.only_undefined && (symbol.defined() || is_auxiliary(file, symbol))) continue;
        if (options.only_exported && !exports.contains(symbol)) continue;
        chosen.push_back(&symbol);
        if (names.readable) book.want(symbol.name);
    }
    book.resolve();

    NameFilter filter(names.filter);
    std::vector<Line> lines;
    TextBudget budget(file);
    for (const Symbol* symbol : chosen) {
        if (symbol->name_is_damaged) result.damaged = true;
        std::string name = symbol->name_is_damaged ? "(damaged name)"
                           : names.readable        ? book.readable(symbol->name)
                                                   : std::string(symbol->name);
        if (!filter.accepts(name, symbol->name)) continue;
        budget.spend(name.size() + symbol->name.size());
        lines.push_back({symbol, std::move(name)});
    }
    if (result.damaged) result.notes.push_back(table->damage);
    add_notes(book, result.notes);
    filter.add_note(result.notes);
    if (compiled_later) result.notes.push_back("the file was compiled with gcc -flto; its functions are only created when it is linked");
    if (lines.empty() && table != nullptr) result.reason = filter.active() ? "no symbol matches the filter" : "no symbols of the wanted kind";
    sort_lines(lines, options.order, file);
    result.found = !lines.empty();

    if (target.json != nullptr) {
        write_json(file, lines, table != nullptr && table == file.dynamic_symbols(), target);
    } else {
        write_text(file, lines, options, target);
    }
    return result;
}

}  // namespace abidump
