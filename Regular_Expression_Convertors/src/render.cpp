#include "regauto/render.hpp"

#include <algorithm>
#include <locale>
#include <map>
#include <ostream>
#include <sstream>
#include <vector>

#include "automaton_access.hpp"
#include "regauto/convert.hpp"
#include "regauto/error.hpp"
#include "regauto/unicode.hpp"

namespace regauto {
namespace {

std::string printable(std::string_view text) {
    std::string out;
    for (char32_t symbol : decode_utf8(text)) out += symbol == U' ' ? std::string(" ") : escape_symbol(symbol);
    return out;
}

std::string count_of(std::size_t number, const std::string& noun) {
    return std::to_string(number) + " " + noun + (number == 1 ? "" : "s");
}

constexpr const char* dead_state_note = "The dead state is left out: where a transition is missing, the word is rejected.";
constexpr std::size_t longest_list = 20;

/// Names for the classes with transitions, short enough for the heading of a column or the label of an edge. The name of
/// a large set would be as long as the set and would be repeated at every edge, so such a set is called "set 1", and a
/// legend tells what that means.
class ClassNames {
public:
    explicit ClassNames(const Automaton& automaton) : alphabet_(automaton.alphabet()), names_(alphabet_.size()) {
        std::vector<bool> has_transition(alphabet_.size(), false);
        for (StateId state = 0; state < automaton.state_count(); ++state)
            for (Edge edge : automaton.edges(state)) {
                if (edge.on == epsilon)
                    epsilon_used_ = true;
                else
                    has_transition[edge.on] = true;
            }
        for (ClassId id = 0; id < alphabet_.size(); ++id) {
            if (!has_transition[id]) {
                unused_.push_back(id);
                continue;
            }
            used_.push_back(id);
            names_[id] = alphabet_.label(id);
            if (display_width(names_[id]) <= widest) continue;
            const std::string short_name = "set " + std::to_string(legend_.size() + 1);
            legend_.push_back(short_name + " = " + names_[id]);
            names_[id] = short_name;
        }
    }

    const std::string& operator[](ClassId id) const { return names_[id]; }
    const std::vector<ClassId>& used() const { return used_; }
    bool epsilon_used() const { return epsilon_used_; }
    /// One line for every set with a number.
    const std::vector<std::string>& legend() const { return legend_; }

    /// The classes without any transition, or nothing if there are none.
    std::string unused() const {
        std::string out;
        const std::size_t shown = std::min(unused_.size(), longest_list);
        for (std::size_t i = 0; i < shown; ++i) out += (i == 0 ? "" : ", ") + alphabet_.label(unused_[i]);
        if (shown < unused_.size()) out += " and " + std::to_string(unused_.size() - shown) + " more";
        return out;
    }

private:
    static constexpr std::size_t widest = 24;

    const Alphabet& alphabet_;
    std::vector<std::string> names_;
    std::vector<ClassId> used_;
    std::vector<ClassId> unused_;
    std::vector<std::string> legend_;
    bool epsilon_used_ = false;
};

// ---------------------------------------------------------------------------------------------------- table

constexpr std::size_t widest_target_list = 40;

struct Cell {
    std::vector<std::string> lines;
    std::size_t width = 0;

    void add(std::string line) {
        width = std::max(width, display_width(line));
        lines.push_back(std::move(line));
    }
};

/// `{1,2,3}`, or a plain number for a single target. Long lists go over several lines, so that one crowded state
/// does not make every row wide.
Cell target_cell(const std::vector<StateId>& targets) {
    Cell cell;
    if (targets.empty()) {
        cell.add("-");
        return cell;
    }
    if (targets.size() == 1) {
        cell.add(std::to_string(targets.front()));
        return cell;
    }
    std::string line = "{";
    for (std::size_t i = 0; i < targets.size(); ++i) {
        const std::string item = std::to_string(targets[i]) + (i + 1 < targets.size() ? "," : "}");
        if (line.size() + item.size() > widest_target_list) {
            cell.add(std::move(line));
            line = " ";
        }
        line += item;
    }
    cell.add(std::move(line));
    return cell;
}

class TableWriter {
public:
    /// `title` is the printable form of the expression, or empty.
    TableWriter(std::ostream& out, const Automaton& automaton, const std::string& title, const Limits& limits)
        : out_(out), automaton_(automaton), title_(title), limits_(limits), names_(automaton) {}

    void write() {
        choose_columns();
        measure();
        write_summary();
        write_rows();
        write_notes();
    }

private:
    void choose_columns() {
        if (names_.epsilon_used() || automaton_.kind() == AutomatonKind::epsilon_nfa) {
            columns_.push_back(epsilon);
            headings_.push_back("ε");
        }
        for (ClassId id : names_.used()) {
            columns_.push_back(id);
            headings_.push_back(names_[id]);
        }
    }

    /// Finds the widths of the columns, and refuses a table that is too large before the first character is written.
    /// A row is as high as its most crowded cell, so the size does not follow from the number of rows alone.
    void measure() {
        widths_.push_back(display_width("    state"));
        for (const std::string& heading : headings_) widths_.push_back(display_width(heading));
        const std::size_t most_lines = limits_.max_transitions / widths_.size();
        std::size_t lines = 0;
        for (StateId state = 0; state < automaton_.state_count(); ++state) {
            const std::vector<Cell> row = row_of(state);
            for (std::size_t i = 0; i < row.size(); ++i) widths_[i] = std::max(widths_[i], row[i].width);
            lines += height_of(row);
            if (lines > most_lines)
                throw Error(ErrorKind::transition_limit,
                            "a table for " + count_of(automaton_.state_count(), "state") + " with " +
                                count_of(widths_.size(), "column") + " has more cells than the limit of " +
                                std::to_string(limits_.max_transitions),
                            std::nullopt, "another format or another automaton may be smaller");
        }
    }

    void write_summary() {
        std::string kind(name(automaton_.kind()));
        if (kind[0] >= 'a' && kind[0] <= 'z') kind[0] = static_cast<char>(kind[0] - 'a' + 'A');
        out_ << kind;
        if (!title_.empty()) out_ << " of " << title_;
        const std::vector<StateId> accepting = automaton_.accepting_states();
        out_ << "\n" << count_of(automaton_.state_count(), "state") << ", start " << automaton_.start() << ", ";
        if (accepting.empty()) {
            out_ << "no state accepts";
        } else if (accepting.size() > longest_list) {
            out_ << accepting.size() << " accepting states";
        } else {
            out_ << "accepting ";
            for (std::size_t i = 0; i < accepting.size(); ++i) out_ << (i == 0 ? "" : ", ") << accepting[i];
        }
        out_ << "\n\n";
    }

    std::vector<Cell> row_of(StateId state) const {
        std::vector<Cell> row(columns_.size() + 1);
        row[0].add(std::string(state == automaton_.start() ? "->" : "  ") + (automaton_.accepting(state) ? "* " : "  ") +
                   std::to_string(state));
        const EdgeList edges = automaton_.edges(state);
        const Edge* edge = edges.begin();
        std::vector<StateId> targets;
        for (std::size_t i = 0; i < columns_.size(); ++i) {
            targets.clear();
            for (; edge != edges.end() && edge->on == columns_[i]; ++edge) targets.push_back(edge->to);
            row[i + 1] = target_cell(targets);
        }
        return row;
    }

    static std::size_t height_of(const std::vector<Cell>& row) {
        std::size_t height = 0;
        for (const Cell& cell : row) height = std::max(height, cell.lines.size());
        return height;
    }

    void write_rows() {
        std::vector<Cell> heading_row(1);
        heading_row[0].add("    state");
        for (const std::string& heading : headings_) {
            heading_row.emplace_back();
            heading_row.back().add(heading);
        }
        write_row(heading_row);
        for (std::size_t i = 0; i < widths_.size(); ++i)
            out_ << (i == 0 ? "" : "+") << std::string(widths_[i] + (i == 0 ? 1 : 2), '-');
        out_ << "\n";
        for (StateId state = 0; state < automaton_.state_count(); ++state) write_row(row_of(state));
    }

    void write_row(const std::vector<Cell>& row) {
        std::string line;
        for (std::size_t y = 0; y < height_of(row); ++y) {
            line.clear();
            for (std::size_t x = 0; x < row.size(); ++x) {
                const std::string text = y < row[x].lines.size() ? row[x].lines[y] : std::string();
                line += (x == 0 ? "" : " | ") + text + std::string(widths_[x] - display_width(text), ' ');
            }
            line.erase(line.find_last_not_of(' ') + 1);
            out_ << line << "\n";
        }
    }

    void write_notes() {
        out_ << "\n-> start   * accepting" << (columns_.empty() ? "" : "   - no transition") << "\n";
        for (const std::string& line : names_.legend()) out_ << "  " << line << "\n";
        const std::string unused = names_.unused();
        if (!unused.empty()) out_ << "No transition anywhere on: " << unused << "\n";
        if (automaton_.deterministic() && !automaton_.complete()) out_ << dead_state_note << "\n";
    }

    std::ostream& out_;
    const Automaton& automaton_;
    const std::string& title_;
    const Limits& limits_;
    const ClassNames names_;
    std::vector<ClassId> columns_;
    std::vector<std::string> headings_;
    std::vector<std::size_t> widths_; // of the column of states and of all others
};

// ------------------------------------------------------------------------------------------------- Graphviz

/// A text for the inside of a double-quoted string of the dot language. Labels treat the backslash as an escape and `&`
/// as the beginning of an HTML entity, so both have to be masked besides the quote.
std::string dot_escaped(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
        if (c == '&') out += "amp;";
    }
    return out;
}

/// Inserts line breaks into a long text, but not into an escape such as \u{3B1}.
std::vector<std::string> wrapped(const std::string& text) {
    constexpr std::size_t widest_line = 80;
    std::vector<std::string> lines(1);
    std::size_t width = 0;
    const std::u32string symbols = decode_utf8(text);
    for (std::size_t i = 0; i < symbols.size();) {
        std::size_t end = i + 1;
        if (symbols[i] == U'\\' && end < symbols.size()) {
            const char32_t letter = symbols[end++];
            if (letter == U'x') end = std::min(end + 2, symbols.size());
            if (letter == U'u') end = std::min(symbols.find(U'}', end), symbols.size() - 1) + 1;
        }
        const std::string piece = encode_utf8(std::u32string_view(symbols).substr(i, end - i));
        if (width + display_width(piece) > widest_line) {
            lines.emplace_back();
            width = 0;
        }
        lines.back() += piece;
        width += display_width(piece);
        i = end;
    }
    return lines;
}

void write_dot(std::ostream& out, const Automaton& automaton, const std::string& title) {
    std::string graph(name(automaton.kind()));
    std::replace(graph.begin(), graph.end(), '-', '_');
    std::replace(graph.begin(), graph.end(), ' ', '_');
    out << "digraph " << graph << " {\n";
    if (automaton.deterministic() && !automaton.complete()) out << "  // " << dead_state_note << "\n";
    out << "  rankdir=LR;\n";

    // What stands above the drawing: the title and whatever is needed to understand the labels.
    const ClassNames names(automaton);
    std::vector<std::string> notes = names.legend();
    const auto is_any_other = [&names](ClassId id) { return names[id] == "any other"; };
    if (std::any_of(names.used().begin(), names.used().end(), is_any_other) && !names.unused().empty())
        notes.push_back("no transition on: " + names.unused());
    if (!title.empty() || !notes.empty()) {
        out << "  label=\"";
        if (!title.empty()) out << dot_escaped(std::string(name(automaton.kind())) + " of " + title);
        if (!title.empty() && !notes.empty()) out << "\\n";
        for (const std::string& note : notes)
            for (const std::string& line : wrapped(note)) out << dot_escaped(line) << "\\l"; // ends a line on the left
        out << "\";\n  labelloc=t;\n";
    }

    out << "  node [shape=circle];\n  entry [shape=point, label=\"\"];\n";
    for (StateId state = 0; state < automaton.state_count(); ++state)
        out << "  s" << state << " [label=\"" << state << "\"" << (automaton.accepting(state) ? ", shape=doublecircle" : "")
            << "];\n";
    out << "  entry -> s" << automaton.start() << ";\n";

    std::map<StateId, std::vector<ClassId>> by_target;
    for (StateId state = 0; state < automaton.state_count(); ++state) {
        by_target.clear();
        for (Edge edge : automaton.edges(state)) by_target[edge.to].push_back(edge.on);
        for (const auto& [target, classes] : by_target) {
            out << "  s" << state << " -> s" << target << " [label=\"";
            for (std::size_t i = 0; i < classes.size(); ++i)
                out << (i == 0 ? "" : ", ") << (classes[i] == epsilon ? "ε" : dot_escaped(names[classes[i]]));
            out << "\"];\n";
        }
    }
    out << "}\n";
}

// ----------------------------------------------------------------------------------------------------- JSON

std::string json_string(std::string_view text) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string out = "\"";
    for (char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (byte < 0x20 || byte == 0x7F) {
            out += std::string("\\u00") + digits[byte >> 4] + digits[byte & 0xF];
        } else {
            out += c;
        }
    }
    return out + "\"";
}

std::string json_ranges(const SymbolSet& set) {
    std::string out = "[";
    for (SymbolRange range : set.ranges())
        out += (out.size() == 1 ? "[" : ", [") + std::to_string(std::uint32_t{range.first}) + ", " +
               std::to_string(std::uint32_t{range.last}) + "]";
    return out + "]";
}

void write_json(std::ostream& out, const Automaton& automaton, const std::string& expression) {
    const Alphabet& alphabet = automaton.alphabet();
    out << "{\n  \"kind\": " << json_string(name(automaton.kind())) << ",\n";
    if (!expression.empty()) out << "  \"expression\": " << json_string(expression) << ",\n";
    out << "  \"alphabet\": " << json_ranges(alphabet.symbols()) << ",\n  \"classes\": [";
    for (ClassId id = 0; id < alphabet.size(); ++id)
        out << (id == 0 ? "" : ",") << "\n    {\"id\": " << id << ", \"label\": " << json_string(alphabet.label(id))
            << ", \"symbols\": " << json_ranges(alphabet[id]) << "}";
    out << "\n  ],\n  \"states\": " << automaton.state_count() << ",\n  \"start\": " << automaton.start()
        << ",\n  \"accepting\": [";
    bool first = true;
    for (StateId state : automaton.accepting_states()) {
        out << (first ? "" : ", ") << state;
        first = false;
    }
    out << "],\n";
    if (automaton.deterministic())
        out << "  \"complete\": " << (automaton.complete() ? "true" : "false") << ",\n";
    out << "  \"transitions\": [";
    first = true;
    for (StateId state = 0; state < automaton.state_count(); ++state)
        for (Edge edge : automaton.edges(state)) {
            out << (first ? "" : ",") << "\n    {\"from\": " << state << ", \"class\": ";
            if (edge.on == epsilon)
                out << "null";
            else
                out << edge.on;
            out << ", \"to\": " << edge.to << "}";
            first = false;
        }
    out << (first ? "" : "\n  ") << "]\n}\n";
}

// -------------------------------------------------------------------------------------------- plain numbers

// This format names every symbol on its own, so it is only sensible for alphabets of a size people write down.
constexpr std::size_t most_plain_symbols = 1000;

void write_plain(std::ostream& out, const Automaton& automaton, const Limits& limits) {
    require_deterministic(automaton, "the plain format");

    // A dead state has no place in this format. Only the start is always there.
    const std::vector<bool> productive = productive_states(automaton);
    const auto shown = [&productive](Edge edge) { return productive[edge.to]; };
    std::vector<std::uint32_t> number(automaton.state_count());
    std::uint32_t states = 0;
    for (StateId state = 0; state < automaton.state_count(); ++state)
        if (productive[state] || state == automaton.start()) number[state] = ++states;

    std::vector<bool> used(automaton.alphabet().size(), false);
    for (StateId state = 0; state < automaton.state_count(); ++state)
        for (Edge edge : automaton.edges(state))
            if (shown(edge)) used[edge.on] = true;
    std::size_t symbol_count = 0;
    for (ClassId id = 0; id < used.size(); ++id)
        if (used[id]) symbol_count += automaton.alphabet()[id].size();
    if (symbol_count > most_plain_symbols)
        throw Error(ErrorKind::alphabet_too_large,
                    "the plain format lists every symbol, but " + std::to_string(symbol_count) +
                        " symbols have transitions (at most " + std::to_string(most_plain_symbols) + ")",
                    std::nullopt, "restrict the alphabet or use another format");

    struct Named {
        char32_t symbol;
        ClassId id;
    };
    std::vector<Named> symbols;
    for (ClassId id = 0; id < used.size(); ++id) {
        if (!used[id]) continue;
        for (SymbolRange range : automaton.alphabet()[id].ranges())
            for (char32_t symbol = range.first; symbol <= range.last; ++symbol) symbols.push_back({symbol, id});
    }
    std::sort(symbols.begin(), symbols.end(), [](Named a, Named b) { return a.symbol < b.symbol; });

    std::size_t transition_count = 0;
    for (StateId state = 0; state < automaton.state_count(); ++state)
        for (Edge edge : automaton.edges(state))
            if (shown(edge)) transition_count += automaton.alphabet()[edge.on].size();
    if (transition_count > limits.max_transitions) transitions_exceeded("list of single symbols", limits);

    // White space is unprintable for escape_symbol, except for the forms \n and \t, which are written as numbers here.
    const auto spelled = [](char32_t symbol) -> std::string {
        if (symbol >= U'\t' && symbol <= U'\r') return std::string("\\x0") + "9ABCD"[symbol - U'\t'];
        return escape_symbol(symbol);
    };
    out << states << "\n";
    for (std::uint32_t i = 1; i <= states; ++i) out << i << " ";
    out << "\n" << symbols.size() << "\n";
    for (Named named : symbols) out << spelled(named.symbol) << " ";
    out << "\n" << number[automaton.start()] << "\n";
    const std::vector<StateId> accepting = automaton.accepting_states();
    out << accepting.size() << "\n";
    for (StateId state : accepting) out << number[state] << " ";
    out << "\n" << transition_count << "\n";
    for (StateId state = 0; state < automaton.state_count(); ++state)
        for (Named named : symbols) {
            const std::optional<StateId> next = automaton.next(state, named.id);
            if (next && shown({named.id, *next}))
                out << number[state] << " " << spelled(named.symbol) << " " << number[*next] << "\n";
        }
}

} // namespace

void render(std::ostream& out, const Automaton& automaton, Format format, const RenderOptions& options) {
    const std::string title = printable(options.expression); // finds invalid UTF-8 before anything is written
    const std::ostream::sentry ready(out);
    if (!ready) return;

    // The formats are fixed, whatever the stream of the caller is set to: hexadecimal numbers, a field width, or a
    // language that writes 1.000 for a thousand. So the same buffer is written through a stream with standard settings.
    // The buffer is attached last, because its own locale has to stay as it is.
    std::ostream plain(nullptr);
    plain.imbue(std::locale::classic());
    plain.rdbuf(out.rdbuf());
    switch (format) {
    case Format::table: TableWriter(plain, automaton, title, options.limits).write(); break;
    case Format::dot: write_dot(plain, automaton, title); break;
    case Format::json: write_json(plain, automaton, options.expression); break;
    case Format::plain: write_plain(plain, automaton, options.limits); break;
    }
    if (!plain) out.setstate(std::ios::badbit);
}

std::string render(const Automaton& automaton, Format format, const RenderOptions& options) {
    std::ostringstream out;
    render(out, automaton, format, options);
    return out.str();
}

} // namespace regauto
