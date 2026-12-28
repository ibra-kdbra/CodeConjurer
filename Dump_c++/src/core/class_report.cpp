#include <algorithm>

#include "binary.h"
#include "name_notes.h"
#include "report.h"
#include "text.h"

namespace abidump {
namespace {

// Classes can be connected in a way that makes the tree much larger than the file.
constexpr std::size_t max_depth = 200;
constexpr std::size_t max_lines_of_class = 10'000;
constexpr std::size_t max_characters = std::size_t{256} << 20;

/// A base class at its place in the tree of one class.
struct Node {
    const BaseClass* base = nullptr;
    std::optional<std::int64_t> offset;  ///< from the start of the class at the top; nothing if it is not known
    std::size_t depth = 0;
};

/// The number of characters for a line of text or the object of a base class in JSON, with some room for numbers. The members of
/// an object stand on lines of their own, and each level is indented by two brackets.
std::size_t characters_for(const Node& node, std::size_t names, bool as_json) {
    return as_json ? 200 + 9 * 4 * node.depth + names : 40 + 4 * node.depth + names;
}

/// The base classes of `info` from top to bottom, the way they are printed. With `whole_tree` also their base classes, as long as
/// there are `characters` left for them.
std::vector<Node> list_bases(const Binary& binary, const ShownNames& names, const ClassInfo& info, bool whole_tree, bool as_json,
                             std::size_t& characters, bool& cut) {
    std::vector<Node> nodes, waiting;
    const auto add = [&](const ClassInfo& derived, const std::optional<std::int64_t>& start, std::size_t depth) {
        const std::size_t first = waiting.size();
        for (const BaseClass& base : derived.bases) {
            Node node{&base, std::nullopt, depth};
            if (start && base.is_virtual) node.offset = binary.tables.virtual_base_offset(info, *start, base);
            if (start && !base.is_virtual) node.offset = abidump::add(*start, base.offset);
            waiting.push_back(node);
        }
        std::reverse(waiting.begin() + static_cast<std::ptrdiff_t>(first), waiting.end());
    };
    add(info, 0, 1);
    while (!waiting.empty()) {
        const Node node = waiting.back();
        waiting.pop_back();
        if (whole_tree) {
            const std::size_t needed = characters_for(node, names.cost("_ZTI" + node.base->type), as_json);
            if (nodes.size() >= max_lines_of_class || needed > characters) {
                cut = true;
                break;
            }
            characters -= needed;
        }
        nodes.push_back(node);
        if (!whole_tree || !node.base->info) continue;
        const ClassInfo& next = binary.classes.classes()[*node.base->info];
        if (node.depth >= max_depth) {
            cut = cut || !next.bases.empty();
            continue;
        }
        add(next, node.offset, node.depth + 1);
    }
    return nodes;
}

std::string base_name(const ShownNames& names, const BaseClass& base) {
    return base.type.empty() ? "(unknown class)" : names.class_of("_ZTI" + base.type);
}

std::string base_text(const ShownNames& names, const Node& node) {
    std::string text = node.base->is_virtual ? "virtual " : "";
    text += printable(base_name(names, *node.base));
    text += node.offset ? " (offset " + std::to_string(*node.offset) : " (offset not known";
    if (!node.base->is_public) text += ", not public";
    if (!node.base->info) text += ", other library";
    return text + ")";
}

struct Entry {
    const ClassInfo* info;
    std::string name;
    std::vector<Node> bases;
};

void write_text(const ShownNames& names, const std::vector<Entry>& entries, bool tree, const ReportTarget& target) {
    std::ostream& out = *target.text;
    if (!entries.empty() && !target.heading.empty()) out << target.heading << '\n';
    for (const Entry& entry : entries) {
        if (!out) return;
        out << printable(entry.name);
        for (std::size_t i = 0; i < entry.bases.size(); ++i) {
            const Node& node = entry.bases[i];
            if (tree) {
                out << '\n' << std::string(4 * node.depth, ' ');
            } else {
                out << (i == 0 ? " : " : ", ");
            }
            out << base_text(names, node);
        }
        out << '\n';
    }
}

void write_json(const Binary& binary, const ShownNames& names, const std::vector<Entry>& entries, const ReportTarget& target) {
    JsonWriter& json = *target.json;
    json.begin_object();
    json.member("file", target.title);
    json.member("format", binary.file.description());
    json.key("classes");
    json.begin_array();
    for (const Entry& entry : entries) {
        json.begin_object();
        json.member("name", entry.name);
        json.member("mangled", "_ZTI" + entry.info->type);
        json.key("address");
        json.address(entry.info->place.offset);
        const Section* section = binary.image.section_of(entry.info->place);
        json.member("section", section != nullptr ? section->name : std::string_view());
        json.key("bases");
        json.begin_array();
        std::size_t depth = 1;  // of the array that is open
        for (std::size_t i = 0; i < entry.bases.size(); ++i) {
            const Node& node = entry.bases[i];
            for (; depth > node.depth; --depth) {
                json.end_array();
                json.end_object();
            }
            json.begin_object();
            json.member("name", base_name(names, *node.base));
            json.member("mangled", "_ZTI" + node.base->type);
            json.key("offset");
            if (node.offset) {
                json.number(*node.offset);
            } else {
                json.null();
            }
            json.member("virtual", node.base->is_virtual);
            json.member("public", node.base->is_public);
            json.member("other_library", !node.base->info.has_value());
            if (i + 1 < entry.bases.size() && entry.bases[i + 1].depth > node.depth) {
                json.key("bases");
                json.begin_array();
                ++depth;
            } else {
                json.end_object();
            }
        }
        for (; depth > 1; --depth) {
            json.end_array();
            json.end_object();
        }
        json.end_array();
        json.end_object();
    }
    json.end_array();
    json.end_object();
}

}  // namespace

ReportResult report_classes(const ElfFile& file, const ClassOptions& options, const NameOptions& name_options, const ReportTarget& target) {
    const Binary binary(file);
    std::vector<std::string> symbols;
    for (const ClassInfo& info : binary.classes.classes()) {
        symbols.push_back("_ZTI" + info.type);
        for (const BaseClass& base : info.bases) {
            if (!base.info) symbols.push_back("_ZTI" + base.type);
        }
    }
    ShownNames names(name_options.readable);
    for (const std::string& symbol : symbols) names.want(symbol);
    names.resolve();

    ReportResult result;
    NameFilter filter(name_options.filter);
    std::vector<Entry> entries;
    bool cut = false;
    std::size_t characters = max_characters;
    TextBudget budget(file);
    for (const ClassInfo& info : binary.classes.classes()) {
        std::string name = names.class_of("_ZTI" + info.type);
        if (!filter.accepts(name)) continue;
        budget.spend(names.cost("_ZTI" + info.type));
        entries.push_back({&info, std::move(name), list_bases(binary, names, info, options.tree, target.json != nullptr, characters, cut)});
        if (options.tree) continue;
        for (const Node& node : entries.back().bases) budget.spend(names.cost("_ZTI" + node.base->type));
    }

    result.damaged = add_file_notes(binary, result.notes);
    for (const std::string& problem : binary.classes.problems()) result.notes.push_back(problem);
    if (!binary.classes.problems().empty()) result.damaged = true;
    if (cut) {
        result.notes.push_back("a tree was cut: it has more than " + std::to_string(max_lines_of_class) + " lines or " +
                               std::to_string(max_depth) + " levels, or all trees together are too long");
    }
    add_notes(names.book(), result.notes);
    filter.add_note(result.notes);
    result.found = !entries.empty();
    if (!result.found && !result.damaged) {
        const std::vector<const Symbol*>& all = binary.symbols.all();
        const bool has_tables = std::any_of(all.begin(), all.end(), [&](const Symbol* symbol) {
            return starts_with(symbol->name, "_ZTV") && symbol->defined() && !binary.image.is_copy(binary.image.place_of(*symbol));
        });
        if (filter.active() && !binary.classes.classes().empty()) {
            result.reason = "no class of this file matches the filter";
        } else if (binary.classes.without_data() != 0) {
            result.reason = "the file has the names of classes, but not their type information (is it a file with debug "
                                   "information only?)";
        } else if (has_tables) {
            result.reason = "the file has virtual tables, but no type information about classes; it was compiled without "
                                   "RTTI (-fno-rtti)";
        } else {
            result.reason = missing_classes_note(binary, "type information about classes");
        }
    }

    if (target.json != nullptr) {
        write_json(binary, names, entries, target);
    } else {
        write_text(names, entries, options.tree, target);
    }
    return result;
}

}  // namespace abidump
