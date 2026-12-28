// Compares the results with what other programs say: the compilers, nm and a program that measures its own objects.
#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <iterator>
#include <map>
#include <set>
#include <sstream>

#include "json_reader.h"
#include "process.h"
#include "samples.h"
#include "tables.h"

namespace abidump::test {
namespace {

/// One word of a table: an entry in front of the rows or a row.
struct Word {
    Json json;
    bool is_row = false;
};

struct FileTable {
    std::string class_name;
    std::vector<Word> words;
};

/// All tables of a file by mangled name, as a list of words without a gap.
std::map<std::string, FileTable> words_of(const std::string& path) {
    const RunResult result = run_program({path, "vtables", "--all", "--json"});
    EXPECT_EQ(result.status, 0) << result.err;
    std::map<std::string, FileTable> tables;
    const Json document = Json::parse(result.out);
    for (const Json& table : document["files"][0]["vtables"].items) {
        if (table["kind"].text == "vtt") continue;
        FileTable& entry = tables[table["mangled"].text];
        entry.class_name = table["class"].text;
        for (const Json& part : table["parts"].items) {
            for (const Json& word : part["front"].items) entry.words.push_back({word, false});
            for (const Json& word : part["rows"].items) entry.words.push_back({word, true});
        }
        EXPECT_EQ(entry.words.size() * 8, table["size"].number) << table["mangled"].text << ": the entries must fill the whole table";
    }
    return tables;
}

std::string without(std::string text, const std::string& part) {
    for (std::size_t place; (place = text.find(part)) != std::string::npos;) text.erase(place, part.size());
    return text;
}

bool ends_with(const std::string& text, const std::string& end) {
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

/// Checks a word against a line of `g++ -fdump-lang-class`, without the number and the cast in front.
void compare_with_gcc(const Word& word, const std::string& line) {
    const std::string kind = word.json["kind"].text;
    if (!word.is_row) {
        if (kind == "type information") {
            EXPECT_EQ(line.rfind("(& _ZTI", 0), 0u) << line;
        } else {
            EXPECT_EQ(static_cast<long long>(word.json["value"].number), static_cast<long long>(line[0] == '-' ? std::stoll(line) : std::stoull(line)));
        }
        return;
    }
    if (kind == "null") {
        EXPECT_EQ(line, "0");
        return;
    }
    if (line == "__cxa_pure_virtual" || line == "__cxa_deleted_virtual") {
        EXPECT_EQ(kind, line == "__cxa_pure_virtual" ? "pure virtual" : "deleted virtual");
        return;
    }
    EXPECT_EQ(kind, "function");
    const std::size_t thunk = line.find("::_ZT");
    if (thunk != std::string::npos) {
        EXPECT_EQ(word.json["mangled"].text, line.substr(thunk + 2));
        return;
    }
    // GCC writes names without parameters and without ABI tags.
    const std::string name = without(without(word.json["name"].text, "[abi:v2]"), "(anonymous namespace)::");
    const std::string expected = without(line, "{anonymous}::");
    EXPECT_EQ(name.substr(0, expected.size()), expected);
    EXPECT_EQ(name.substr(expected.size(), 1), "(");
}

TEST(Referee, LayoutsOfGcc) {
    for (const char* source : {"fleet", "shapes", "virtuals"}) {
        GET_SAMPLE(dump, source, "gcc", "dump");
        const std::vector<unsigned char> bytes = read_file(dump);
        const std::vector<std::string> lines = split_lines(std::string(bytes.begin(), bytes.end()));
        for (const char* kind : {"object", "shared", "fixed-O0"}) {
            GET_SAMPLE(path, source, "gcc", kind);
            SCOPED_TRACE(path);
            const std::map<std::string, FileTable> tables = words_of(path);
            std::size_t compared = 0;
            for (std::size_t i = 0; i < lines.size(); ++i) {
                // shapes::Bottom::_ZTVN6shapes6BottomE: 22 entries
                const std::size_t name = std::min(lines[i].find("_ZTV"), lines[i].find("_ZTC")), colon = lines[i].rfind(": ");
                if (name == std::string::npos || !ends_with(lines[i], " entries") || colon == std::string::npos) continue;
                const std::string mangled = lines[i].substr(name, colon - name);
                const auto found = tables.find(mangled);
                ASSERT_NE(found, tables.end()) << mangled << " is not shown";
                const std::vector<Word>& words = found->second.words;
                ASSERT_EQ(words.size(), std::stoul(lines[i].substr(colon + 2))) << mangled;
                for (std::size_t k = 0; k < words.size(); ++k) {
                    // 48    (int (*)(...))shapes::Bottom::~Bottom
                    std::string line = lines[i + 1 + k];
                    SCOPED_TRACE(mangled + " " + line);
                    ASSERT_EQ(std::stoul(line), 8 * k);
                    line = line.substr(line.find_first_not_of(' ', line.find(' ')));
                    const std::string cast = "(int (*)(...))";
                    if (line.rfind(cast, 0) == 0) line = line.substr(cast.size());
                    compare_with_gcc(words[k], line);
                }
                ++compared;
            }
            EXPECT_EQ(compared, std::string(source) == "fleet" ? 3u : tables.size());
        }
    }
}

/// `text` without everything between `<` and `>`. Clang prints the names of its templates partly without arguments.
std::string without_arguments(const std::string& text) {
    std::string result;
    int depth = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const bool is_operator = i >= 8 && text.compare(i - 8, 8, "operator") == 0;
        if (text[i] == '<' && !is_operator) ++depth;
        if (depth == 0) result += text[i];
        if (text[i] == '>' && depth > 0) --depth;
    }
    return result;
}

/// Checks a word against a line of Clang without its number.
bool fits_clang(const Word& word, const std::string& line) {
    const std::string kind = word.json["kind"].text;
    const auto number = [&] { return std::stod(line.substr(line.rfind('(') + 1)); };
    if (!word.is_row) {
        if (kind == "type information") return ends_with(line, " RTTI");
        if (word.json["value"].number != number()) return false;
        const auto is = [&](const char* title) { return line.rfind(title, 0) == 0; };
        if (kind == "distance to start") return is("offset_to_top (");
        const bool may_be_base = kind == "virtual base offset" || kind == "offset", may_be_call = kind == "call offset" || kind == "offset";
        return (may_be_base && is("vbase_offset (")) || (may_be_call && is("vcall_offset ("));
    }
    if (line.rfind("[unused] ", 0) == 0) return kind == "null";
    if (kind == "pure virtual") return ends_with(line, " [pure]");
    if (kind == "deleted virtual") return ends_with(line, " [deleted]");
    if (kind != "function") return false;
    std::string name = word.json["name"].text;
    const std::size_t thunk = name.find("thunk to ");
    if (thunk != std::string::npos) name = name.substr(thunk + 9);
    name = without(name, "[abi:v2]");
    if (word.json.has("destructor")) name += " [" + word.json["destructor"].text + "]";
    // Types of parameters and results have several correct spellings, so only names are compared: up to the last `(`.
    const std::string left = without_arguments(line), right = without_arguments(name);
    const auto head = [](const std::string& text) { return text.substr(0, text.find("operator()") != std::string::npos ? text.find("operator()") + 10 : text.find('(', text.find("(anonymous") == std::string::npos ? 0 : text.rfind("::"))); };
    const std::string clang_name = head(left), own_name = head(right);
    const bool same_kind = ends_with(left, "[complete]") == ends_with(right, "[complete]") && ends_with(left, "[deleting]") == ends_with(right, "[deleting]");
    return same_kind && ends_with(clang_name, own_name);
}

TEST(Referee, LayoutsOfClang) {
    for (const char* source : {"fleet", "shapes", "virtuals"}) {
        GET_SAMPLE(dump, source, "clang", "dump");
        const std::vector<unsigned char> bytes = read_file(dump);
        // `Vtable for 'NAME' (N entries).` or `Construction vtable for ('NAME', 0) in 'NAME' (N entries).`, then `  12 | text` for each
        // entry with remarks between them.
        std::map<std::string, std::vector<std::vector<std::string>>> layouts;  // by the name of the class without arguments
        std::vector<std::string>* current = nullptr;
        for (const std::string& line : split_lines(std::string(bytes.begin(), bytes.end()))) {
            if (line.rfind("Vtable for '", 0) == 0) {
                const std::string name = line.substr(12, line.rfind("' (") - 12);
                layouts[without_arguments(name)].emplace_back();
                current = &layouts[without_arguments(name)].back();
            } else if (line.empty()) {
                current = nullptr;
            } else if (current != nullptr && line.find(" | ") != std::string::npos && line.find('|') < 8) {
                current->push_back(line.substr(line.find(" | ") + 3));
            }
        }
        for (const char* kind : {"object-O0", "shared-O0", "fixed-O0"}) {
            GET_SAMPLE(path, source, "clang", kind);
            SCOPED_TRACE(path);
            std::size_t compared = 0;
            for (const auto& [mangled, table] : words_of(path)) {
                if (mangled.rfind("_ZTV", 0) != 0) continue;
                const auto found = layouts.find(without_arguments(without(table.class_name, "[abi:v2]")));
                if (table.class_name.find(")::Local") != std::string::npos) continue;  // Clang calls a local class only by its last name
                ASSERT_NE(found, layouts.end()) << table.class_name;
                std::string first_problem = "no layout has the right size";
                bool fits = false;
                for (const std::vector<std::string>& layout : found->second) {
                    if (layout.size() != table.words.size()) continue;
                    std::size_t k = 0;
                    while (k < layout.size() && fits_clang(table.words[k], layout[k])) ++k;
                    fits = fits || k == layout.size();
                    if (k < layout.size()) first_problem = layout[k];
                }
                EXPECT_TRUE(fits) << mangled << ": " << first_problem;
                ++compared;
            }
            EXPECT_GE(compared, std::string(source) == "fleet" ? 3u : std::string(source) == "shapes" ? 25u : 12u);
        }
    }
}

/// The lines that are only in one of the two lists.
std::string differences(const std::multiset<std::string>& found, const std::multiset<std::string>& expected) {
    std::vector<std::string> extra, missing;
    std::set_difference(found.begin(), found.end(), expected.begin(), expected.end(), std::back_inserter(extra));
    std::set_difference(expected.begin(), expected.end(), found.begin(), found.end(), std::back_inserter(missing));
    std::string text;
    for (const std::string& line : extra) text += "+ " + line + "\n";
    for (const std::string& line : missing) text += "- " + line + "\n";
    return text;
}

TEST(Referee, NamesOfNm) {
    if (run_command({"nm", "--version"}).status != 0) GTEST_SKIP() << "nm is not installed";
    int compared = 0;
    for (const char* source : {"fleet", "shapes", "virtuals", "letters", "plugin"}) {
        for (const Sample& sample : samples(source)) {
            const auto ends = [&](const char* end) { return ends_with(sample.kind, end); };
            // For files of link time optimization nm asks a plugin of the compiler, and for ARM it may or may not know the lowest bit.
            if (ends("dump") || ends("debug-only") || ends("stripped") || ends("static") || ends("lto-object") || ends("-arm") || ends("-thumb")) continue;
            SCOPED_TRACE(sample.path);
            const RunResult defined = run_command({"nm", "-C", "--defined-only", sample.path}), undefined = run_command({"nm", "-C", "-u", sample.path});
            if (defined.status != 0) continue;  // a machine that this nm does not know
            std::multiset<std::string> expected, found;
            for (const std::string& line : split_lines(defined.out)) {  // 0000000000001139 T name
                const std::string address = line.substr(0, line.find(' ')), name = line.substr(address.size() + 3);
                if (!name.empty() && name[0] != '$') expected.insert(std::string(16 - address.size(), '0') + address + " " + name);
            }
            for (const std::string& line : split_lines(undefined.out)) {  //                  U name
                expected.insert("undefined " + line.substr(line.find_first_not_of(' ') + 2));
            }
            for (std::string line : split_lines(run_program({sample.path, "symbols", "--defined"}).out)) {
                for (std::size_t i = 2; i < 18; ++i) line[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(line[i])));
                found.insert(line.substr(2, 16) + " " + line.substr(22));
            }
            for (const std::string& line : split_lines(run_program({sample.path, "symbols", "--undefined"}).out)) {
                found.insert("undefined " + line.substr(22));
            }
            EXPECT_EQ(differences(found, expected), "");
            ++compared;
        }
    }
    if (compared == 0) GTEST_SKIP() << "there is no file that nm can read";
}

TEST(Referee, OffsetsMeasuredInObjects) {
    for (const char* compiler : {"gcc", "clang"}) {
        GET_SAMPLE(program, "offsets", compiler, "program");
        const RunResult measured = run_command({program});
        ASSERT_EQ(measured.status, 0);
        for (const char* kind : {"object", "shared", "shared-packed", "fixed"}) {
            GET_SAMPLE(path, "shapes", compiler, kind);
            const RunResult result = run_program({path, "classes", "--tree", "--json"});
            ASSERT_EQ(result.status, 0) << result.err;
            std::map<std::string, std::map<std::string, double>> offsets;
            const Json document = Json::parse(result.out);
            for (const Json& entry : document["files"][0]["classes"].items) {
                std::vector<const Json*> todo;
                for (const Json& base : entry["bases"].items) todo.push_back(&base);
                while (!todo.empty()) {
                    const Json& base = *todo.back();
                    todo.pop_back();
                    offsets[entry["name"].text].emplace(base["name"].text, base["offset"].number);
                    if (!base.has("bases")) continue;
                    for (const Json& next : base["bases"].items) todo.push_back(&next);
                }
            }
            int count = 0;
            std::istringstream lines(measured.out);
            std::string derived, base;
            for (double offset = 0; lines >> derived >> base >> offset; ++count) {
                ASSERT_EQ(offsets[derived].count(base), 1u) << derived << " " << base;
                EXPECT_EQ(offsets[derived][base], offset) << path << " " << derived << " " << base;
            }
            EXPECT_EQ(count, 15);
        }
    }
}

}  // namespace
}  // namespace abidump::test
