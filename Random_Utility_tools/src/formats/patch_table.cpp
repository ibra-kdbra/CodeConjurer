#include "formats/patch_table.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <tuple>
#include <utility>

#include "model/text.hpp"

namespace fm {
namespace {

// More columns than any table has. Further fields are only counted, so that a damaged file does
// not need much more memory than its own size.
constexpr std::size_t kMostFields = 1000;

struct Row {
    int line = 0;
    std::vector<std::string> fields; // the first ones
    std::size_t count = 0;
    bool blank = true;
};

std::string lowered(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return text;
}

// Line breaks become blanks; blanks at both ends do not count.
std::string tidy(const std::string& field) {
    std::string text;
    for (std::size_t i = 0; i < field.size(); ++i) {
        if (field[i] == '\r' && i + 1 < field.size() && field[i + 1] == '\n') continue;
        text += field[i] == '\n' || field[i] == '\r' || field[i] == '\t' ? ' ' : field[i];
    }
    const std::size_t first = text.find_first_not_of(' ');
    if (first == std::string::npos) return "";
    return withoutCharacters(text.substr(first, text.find_last_not_of(' ') - first + 1), "");
}

// Calls `use` for each row that is not blank.
template <typename Function>
void splitTable(const std::string& text, Function use) {
    Row row;
    row.line = 1;
    std::string field;
    int line = 1;
    int quoteLine = 0;
    bool inQuotes = false;
    const auto endField = [&] {
        std::string value = tidy(field);
        field.clear();
        row.blank = row.blank && value.empty();
        if (row.count++ < kMostFields) row.fields.push_back(std::move(value));
    };
    const auto endRow = [&] {
        endField();
        if (!row.blank) use(row);
        row = Row();
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const bool pair = c == '\r' && i + 1 < text.size() && text[i + 1] == '\n';
        if (inQuotes) {
            if (c == '"' && i + 1 < text.size() && text[i + 1] == '"') {
                field += '"';
                ++i;
            } else if (c == '"') {
                inQuotes = false;
            } else {
                field += c;
                if (c == '\n' || (c == '\r' && !pair)) ++line;
            }
        } else if (c == '"' && field.find_first_not_of(' ') == std::string::npos) {
            field.clear();
            inQuotes = true;
            quoteLine = line;
        } else if (c == ',') {
            endField();
        } else if (c == '\n' || c == '\r') {
            if (pair) ++i;
            endRow();
            row.line = ++line;
        } else {
            field += c;
        }
    }
    if (inQuotes) throw FormatError("line " + std::to_string(quoteLine) + ": a quotation mark has no end");
    endRow();
}

enum Column { Type, BankName, Name, Msb, Lsb, Program, Columns };
const std::array<std::string, Columns> kColumnNames = {"Type", "Bank", "Name", "MSB", "LSB", "PC"};

struct Layout {
    std::array<std::size_t, Columns> place{{0, 1, 3, 4, 5, 6}}; // type, bank, number, name, MSB, LSB, PC, category
    std::size_t fields = 8;
};

bool isNumber(const std::string& text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

// Finds out whether the first row holds the names of the columns.
bool readColumnNames(const Row& row, Layout& layout) {
    std::array<std::vector<std::size_t>, Columns> found;
    for (std::size_t i = 0; i < row.fields.size(); ++i)
        for (std::size_t column = 0; column < Columns; ++column)
            if (lowered(row.fields[i]) == lowered(kColumnNames[column])) found[column].push_back(i);
    const bool named = !found[Msb].empty() || !found[Lsb].empty() || !found[Program].empty();
    const bool numbers = row.fields.size() > layout.place[Program] &&
                         (isNumber(row.fields[layout.place[Msb]]) || isNumber(row.fields[layout.place[Lsb]]) ||
                          isNumber(row.fields[layout.place[Program]]));
    if (!named && (numbers || row.count != layout.fields)) return false;
    if (named && numbers) return false;

    std::string missing;
    for (std::size_t column = 0; column < Columns; ++column) {
        if (found[column].empty()) missing += (missing.empty() ? "" : ", ") + kColumnNames[column];
        else if (found[column].size() > 1)
            throw FormatError("line " + std::to_string(row.line) + ": there are two columns with the name " + kColumnNames[column]);
        else layout.place[column] = found[column].front();
    }
    if (!missing.empty())
        throw FormatError("line " + std::to_string(row.line) + " holds the names of the columns, but these are missing: " + missing);
    layout.fields = row.count;
    return true;
}

struct Entry {
    std::array<std::string, 3> texts; // type, bank, name
    int msb, lsb, program;
};

// The beginning of a long field, for a message.
std::string shortened(const std::string& text) {
    std::size_t end = 60;
    if (text.size() <= end) return text;
    while (end > 0 && (text[end] & 0xC0) == 0x80) --end; // not in the middle of a character
    return text.substr(0, end) + "...";
}

Entry readEntry(const Row& row, const Layout& layout) {
    const std::string place = "line " + std::to_string(row.line) + ": ";
    if (row.count != layout.fields)
        throw FormatError(place + std::to_string(row.count) + (row.count == 1 ? " field" : " fields") + " instead of " +
                          std::to_string(layout.fields));
    const auto numberOf = [&](Column column, int largest) {
        const std::string& text = row.fields[layout.place[column]];
        std::string digits = text.substr(std::min(text.find_first_not_of('0'), text.size()));
        if (digits.empty()) digits = "0";
        const int value = isNumber(text) && digits.size() <= 3 ? std::stoi(digits) : -1;
        if (value < 0 || value > largest)
            throw FormatError(place + kColumnNames[column] + " is \"" + shortened(text) + "\", but it has to be a whole number from 0 to " + std::to_string(largest));
        return value;
    };
    return {{row.fields[layout.place[Type]], row.fields[layout.place[BankName]], row.fields[layout.place[Name]]},
            numberOf(Msb, 127),
            numberOf(Lsb, 127),
            numberOf(Program, 128)};
}

} // namespace

std::vector<PatchSet> readPatchTable(const std::string& text, bool skipBad, Report& report, TableSummary& summary) {
    constexpr int kMostMessages = 10;
    const std::size_t start = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    Layout layout;
    std::vector<PatchSet> sets;
    std::map<std::pair<std::string, std::string>, std::size_t> setOf;
    std::map<std::tuple<std::size_t, int, int>, std::size_t> bankOf; // set, MSB, LSB
    int doubled = 0;
    std::string firstBad;
    bool isFirst = true;
    splitTable(start == 0 ? text : text.substr(start), [&](const Row& row) {
        const bool holdsNames = isFirst && readColumnNames(row, layout);
        isFirst = false;
        if (holdsNames) return;
        Entry entry;
        try {
            entry = readEntry(row, layout);
        } catch (const FormatError& error) {
            if (!skipBad) throw;
            if (summary.bad++ == 0) firstBad = error.what();
            return;
        }
        ++summary.rows;
        const std::size_t set = setOf.emplace(std::make_pair(entry.texts[0], entry.texts[1]), sets.size()).first->second;
        if (set == sets.size()) sets.push_back({entry.texts[0], entry.texts[1], {}});
        std::vector<PatchBank>& banks = sets[set].banks;
        const std::size_t bank = bankOf.emplace(std::make_tuple(set, entry.msb, entry.lsb), banks.size()).first->second;
        if (bank == banks.size()) banks.push_back({entry.msb, entry.lsb, {}});
        std::vector<Patch>& patches = banks[bank].patches; // 129 at most
        const auto known = std::find_if(patches.begin(), patches.end(), [&](const Patch& patch) { return patch.program == entry.program; });
        if (known == patches.end()) {
            patches.push_back({entry.program, entry.texts[2], row.line});
            return;
        }
        if (++doubled <= kMostMessages)
            report.warn("line " + std::to_string(row.line) + ": PC " + std::to_string(entry.program) + " of this bank has a name in line " +
                        std::to_string(known->line) + " already; the later one counts");
        known->name = entry.texts[2];
        known->line = row.line;
    });
    if (doubled > kMostMessages) report.warn(std::to_string(doubled - kMostMessages) + " more lines name a patch again");
    if (summary.bad > 0)
        report.warn(std::to_string(summary.bad) + (summary.bad == 1 ? " line is" : " lines are") + " left out, beginning with " + firstBad);
    return sets;
}

std::string writePatchList(const std::vector<PatchSet>& sets, const std::string& prefix) {
    const std::string list = "List of Patch Sets";
    // Names of sections are the links between the groups, so each one exists only once, also for
    // programs that do not distinguish capital and small letters.
    // The number is the one to try next, so that thousands of equal names take no longer.
    std::map<std::string, int> taken = {{lowered(list), 2}};
    const auto sectionName = [&](std::string name) {
        for (char& c : name) c = c == '[' ? '(' : c == ']' ? ')' : c == '=' ? '-' : c;
        const auto first = taken.emplace(lowered(name), 2);
        if (first.second) return name;
        std::string result;
        do result = name + " (" + std::to_string(first.first->second++) + ")";
        while (!taken.emplace(lowered(result), 2).second);
        return result;
    };

    std::vector<std::string> setNames;
    for (const PatchSet& set : sets) setNames.push_back(sectionName(tidy(prefix + " " + set.type + ":" + set.bank)));

    std::string text = "\n[" + list + "]\nNumSets=" + std::to_string(sets.size()) + "\n";
    for (std::size_t i = 0; i < sets.size(); ++i) text += "Set" + std::to_string(i + 1) + "=" + setNames[i] + "\n";
    std::string patches;
    for (std::size_t i = 0; i < sets.size(); ++i) {
        const auto numbers = [](const PatchBank& bank) { return std::to_string(bank.lsb) + "/" + std::to_string(bank.msb); };
        text += "\n[" + setNames[i] + "]\nType=Banks\nMethod=CC32\nDefault=" + numbers(sets[i].banks.front()) + "\n";
        for (const PatchBank& bank : sets[i].banks) {
            const std::string name = sectionName(tidy(sets[i].type + ": " + sets[i].bank + " Bank " + numbers(bank)));
            text += "Bank" + numbers(bank) + "=" + name + "\n";
            patches += "\n[" + name + "]\nType=Patches\n";
            for (const Patch& patch : bank.patches) patches += std::to_string(patch.program) + "=" + patch.name + "\n";
        }
    }
    text += patches;
    return text;
}

} // namespace fm
