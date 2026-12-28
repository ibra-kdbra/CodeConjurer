#include "reports.h"

#include <sstream>

namespace abidump::test {
namespace {

template <typename Options>
using Report = ReportResult (*)(const ElfFile&, const Options&, const NameOptions&, const ReportTarget&);

template <typename Options>
Text run(Report<Options> report, const Bytes& bytes, const Options& options, const std::string& filter, bool readable) {
    std::ostringstream out;
    const ElfFile file(ByteView(bytes.data(), bytes.size()));
    NamePattern pattern;
    NameOptions names;
    names.readable = readable;
    if (!filter.empty()) {
        pattern = NamePattern(filter, NamePattern::Syntax::regular_expression, false);
        names.filter = &pattern;
    }
    ReportTarget target;
    target.text = &out;
    Text text;
    text.result = report(file, options, names, target);
    text.out = out.str();
    return text;
}

template <typename Options>
Json run_json(Report<Options> report, const Bytes& bytes, const Options& options, const std::string& filter) {
    std::ostringstream out;
    JsonWriter writer(out);
    const ElfFile file(ByteView(bytes.data(), bytes.size()));
    NamePattern pattern;
    NameOptions names;
    if (!filter.empty()) {
        pattern = NamePattern(filter, NamePattern::Syntax::regular_expression, false);
        names.filter = &pattern;
    }
    ReportTarget target;
    target.json = &writer;
    target.title = "memory";
    report(file, options, names, target);
    return Json::parse(out.str());
}

}  // namespace

bool Text::has_note(const std::string& part) const { return notes().find(part) != std::string::npos; }

std::string Text::notes() const {
    std::string all;
    for (const std::string& note : result.notes) all += note + "\n";
    if (!result.reason.empty()) all += result.reason + "\n";
    return all;
}

Text symbols_of(const Bytes& file, const SymbolOptions& options, const std::string& filter, bool readable) {
    return run<SymbolOptions>(report_symbols, file, options, filter, readable);
}
Text tables_of(const Bytes& file, const TableOptions& options, const std::string& filter, bool readable) {
    return run<TableOptions>(report_tables, file, options, filter, readable);
}
Text classes_of(const Bytes& file, const ClassOptions& options, const std::string& filter, bool readable) {
    return run<ClassOptions>(report_classes, file, options, filter, readable);
}
Json symbols_json(const Bytes& file, const SymbolOptions& options) { return run_json<SymbolOptions>(report_symbols, file, options, ""); }
Json tables_json(const Bytes& file, const TableOptions& options, const std::string& filter) {
    return run_json<TableOptions>(report_tables, file, options, filter);
}
Json classes_json(const Bytes& file, const ClassOptions& options) { return run_json<ClassOptions>(report_classes, file, options, ""); }

TableOptions with_numbers() {
    TableOptions options;
    options.numbers = true;
    return options;
}

std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    return lines;
}

}  // namespace abidump::test
