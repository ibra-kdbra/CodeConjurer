// Calls the library for a file in memory and returns the text.
#pragma once

#include <string>
#include <vector>

#include "elf_builder.h"
#include "json_reader.h"
#include "report.h"

namespace abidump::test {

struct Text {
    std::string out;
    ReportResult result;
    bool has_note(const std::string& part) const;
    std::string notes() const;  ///< all notes and the reason, one per line
};

Text symbols_of(const Bytes& file, const SymbolOptions& options = {}, const std::string& filter = "", bool readable = true);
Text tables_of(const Bytes& file, const TableOptions& options = {}, const std::string& filter = "", bool readable = true);
Text classes_of(const Bytes& file, const ClassOptions& options = {}, const std::string& filter = "", bool readable = true);

/// The same as JSON; the object of the one file.
Json symbols_json(const Bytes& file, const SymbolOptions& options = {});
Json tables_json(const Bytes& file, const TableOptions& options = {}, const std::string& filter = "");
Json classes_json(const Bytes& file, const ClassOptions& options = {});

/// Numbers in front of the rows.
TableOptions with_numbers();

std::vector<std::string> lines_of(const std::string& text);

}  // namespace abidump::test
