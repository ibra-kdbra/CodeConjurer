// The four kinds of reports. Each function first works everything out and then writes, so a file that turns out to be
// damaged on the way leaves no half result behind.
#pragma once

#include <ostream>
#include <string>
#include <vector>

#include "elf_file.h"
#include "json_writer.h"
#include "name_pattern.h"

namespace abidump {

/// Where a report goes: lines of text, or one object of a JSON document.
struct ReportTarget {
    std::ostream* text = nullptr;
    JsonWriter* json = nullptr;
    std::string title;    ///< of the file, for JSON
    std::string heading;  ///< written in front of the first line of text, if not empty
};

/// What the caller has to know besides the text.
struct ReportResult {
    bool found = false;               ///< there was at least one line
    bool damaged = false;             ///< a part of the file was not readable; the rest was reported
    std::vector<std::string> notes;   ///< for the person who called, not part of the result
    std::string reason;               ///< why nothing was found; empty if something was found or `damaged` explains it
};

struct NameOptions {
    const NamePattern* filter = nullptr;  ///< null for everything
    bool readable = true;                 ///< false: mangled names only
};

struct SymbolOptions {
    enum class Order { file, address, name, size };
    Order order = Order::file;
    bool dynamic = false;    ///< the table of the dynamic loader even if there is a full one
    bool show_mangled = false, details = false, all = false;
    bool only_defined = false, only_undefined = false, only_exported = false;
};
ReportResult report_symbols(const ElfFile& file, const SymbolOptions& options, const NameOptions& names, const ReportTarget& target);

struct TableOptions {
    bool numbers = false, details = false, aliases = false, undefined = false, all = false;
};
ReportResult report_tables(const ElfFile& file, const TableOptions& options, const NameOptions& names, const ReportTarget& target);

struct ClassOptions {
    bool tree = false;
};
ReportResult report_classes(const ElfFile& file, const ClassOptions& options, const NameOptions& names, const ReportTarget& target);

}  // namespace abidump
