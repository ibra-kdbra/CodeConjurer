#include "regauto/render.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <random>
#include <sstream>
#include <streambuf>

#include "reference.hpp"
#include "regauto/convert.hpp"
#include "regauto/error.hpp"
#include "regauto/match.hpp"
#include "regauto/unicode.hpp"
#include "scratch_file.hpp"

using namespace regauto;

namespace {

ParseOptions over(const std::string& alphabet) {
    ParseOptions options;
    options.alphabet = SymbolSet::parse(alphabet);
    return options;
}

RenderOptions titled(const std::string& expression) {
    RenderOptions options;
    options.expression = expression;
    return options;
}

std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    return lines;
}

// Expressions whose symbols are awkward for one format or another.
const char* const awkward[] = {
    "\"", "\\\\", "\\n", "\\r\\n|\\t", "&lt;", "<b>|>", "[^\"]", "a\\|b", "\\{\\}", ";|--|->", "日本|é", "\\x00", "ε|\\ε",
};

// ---------------------------------------------------------------------------------- a small reader for JSON

struct Json {
    std::map<std::string, Json> members;
    std::vector<Json> items;
    std::string text; // strings, numbers and words
    bool is_string = false;

    const Json& operator[](const std::string& name) const { return members.at(name); }
    std::size_t number() const { return std::stoul(text); }
};

class JsonReader {
public:
    explicit JsonReader(const std::string& text) : text_(text) {}

    Json read_all() {
        Json value = read();
        skip();
        if (at_ != text_.size()) throw std::runtime_error("text behind the value");
        return value;
    }

private:
    Json read() {
        Json value;
        skip();
        const char c = peek();
        if (c == '{') {
            list('}', [&] {
                const std::string name = read().text;
                expect(':');
                value.members[name] = read();
            });
        } else if (c == '[') {
            list(']', [&] { value.items.push_back(read()); });
        } else if (c == '"') {
            value.is_string = true;
            for (++at_; peek() != '"'; ++at_) {
                if (static_cast<unsigned char>(peek()) < 0x20) throw std::runtime_error("control character");
                if (peek() != '\\') {
                    value.text += peek();
                    continue;
                }
                ++at_;
                if (peek() == 'u') {
                    append_utf8(value.text, static_cast<char32_t>(std::stoul(text_.substr(at_ + 1, 4), nullptr, 16)));
                    at_ += 4;
                } else if (peek() == '"' || peek() == '\\') {
                    value.text += peek();
                } else {
                    throw std::runtime_error("unexpected escape");
                }
            }
            ++at_;
        } else {
            while (at_ < text_.size() && std::isalnum(static_cast<unsigned char>(text_[at_])) != 0)
                value.text += text_[at_++];
            if (value.text.empty()) throw std::runtime_error("no value");
        }
        return value;
    }

    template <class Item>
    void list(char closing, const Item& item) {
        ++at_;
        skip();
        if (peek() == closing) {
            ++at_;
            return;
        }
        for (;;) {
            item();
            skip();
            if (peek() == closing) break;
            expect(',');
        }
        ++at_;
    }

    char peek() const {
        if (at_ >= text_.size()) throw std::runtime_error("unexpected end");
        return text_[at_];
    }
    void expect(char c) {
        skip();
        if (peek() != c) throw std::runtime_error(std::string("expected ") + c);
        ++at_;
    }
    void skip() {
        while (at_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[at_])) != 0) ++at_;
    }

    const std::string& text_;
    std::size_t at_ = 0;
};

// ------------------------------------------------------------------------------- a small check for Graphviz

/// Accepts the part of the dot language that consists of statements with identifiers, arrows and attribute lists.
/// Returns the number of edges.
std::size_t check_dot(const std::string& text) {
    std::vector<std::string> tokens;
    for (std::size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (std::isspace(static_cast<unsigned char>(c)) != 0) {
            ++i;
        } else if (text.compare(i, 2, "//") == 0) {
            i = std::min(text.find('\n', i), text.size());
        } else if (c == '"') {
            std::size_t end = i + 1;
            while (end < text.size() && text[end] != '"') {
                EXPECT_GE(static_cast<unsigned char>(text[end]), 0x20);
                end += text[end] == '\\' ? 2 : 1;
            }
            EXPECT_LT(end, text.size()) << "string without end";
            tokens.emplace_back("text");
            i = end + 1;
        } else if (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_') {
            const std::size_t first = i;
            while (i < text.size() && (std::isalnum(static_cast<unsigned char>(text[i])) != 0 || text[i] == '_')) ++i;
            tokens.push_back(text.substr(first, i - first));
        } else if (text.compare(i, 2, "->") == 0) {
            tokens.emplace_back("->");
            i += 2;
        } else {
            EXPECT_NE(std::string("{}[]=;,").find(c), std::string::npos) << "stray character " << c;
            tokens.emplace_back(1, c);
            ++i;
        }
    }
    EXPECT_GE(tokens.size(), 4u);
    EXPECT_EQ(tokens[0], "digraph");
    EXPECT_EQ(tokens[2], "{");
    EXPECT_EQ(tokens.back(), "}");
    EXPECT_EQ(std::count(tokens.begin(), tokens.end(), "{"), 1);
    EXPECT_EQ(std::count(tokens.begin(), tokens.end(), "["), std::count(tokens.begin(), tokens.end(), "]"));
    return static_cast<std::size_t>(std::count(tokens.begin(), tokens.end(), "->"));
}

} // namespace

TEST(Table, ShowsStatesSetsAndEpsilon) {
    const std::string table = render(to_epsilon_nfa(Pattern("p*", over("pq"))), Format::table, titled("p*"));
    EXPECT_EQ(table, "Epsilon-NFA of p*\n"
                     "4 states, start 0, accepting 1\n"
                     "\n"
                     "    state | ε     | p\n"
                     "----------+-------+---\n"
                     "->  0     | {1,2} | -\n"
                     "  * 1     | -     | -\n"
                     "    2     | -     | 3\n"
                     "    3     | {1,2} | -\n"
                     "\n"
                     "-> start   * accepting   - no transition\n"
                     "No transition anywhere on: q\n");
}

TEST(Table, ShowsTheDeadStateOnlyWhenComplete) {
    const Automaton automaton = convert(Pattern("p", over("pq")), AutomatonKind::minimal_dfa);
    EXPECT_EQ(render(automaton, Format::table),
              "Minimal DFA\n"
              "2 states, start 0, accepting 1\n"
              "\n"
              "    state | p\n"
              "----------+---\n"
              "->  0     | 1\n"
              "  * 1     | -\n"
              "\n"
              "-> start   * accepting   - no transition\n"
              "No transition anywhere on: q\n"
              "The dead state is left out: where a transition is missing, the word is rejected.\n");
    const std::string full = render(complete(automaton), Format::table);
    EXPECT_NE(full.find("    2     | 2 | 2\n"), std::string::npos) << full;
    EXPECT_EQ(full.find("dead state is left out"), std::string::npos);
}

TEST(Table, AnAutomatonWithoutTransitionsIsStillATable) {
    const std::string table = render(convert(Pattern("()"), AutomatonKind::minimal_dfa), Format::table);
    EXPECT_NE(table.find("1 state, start 0, accepting 0\n"), std::string::npos) << table;
    EXPECT_NE(table.find("->* 0\n"), std::string::npos) << table;
    const std::string nothing = render(convert(Pattern("[^\\d\\D]"), AutomatonKind::minimal_dfa), Format::table);
    EXPECT_NE(nothing.find("no state accepts"), std::string::npos) << nothing;
}

TEST(Table, ColumnsAreAligned) {
    std::mt19937 random(14);
    std::vector<std::string> texts(std::begin(awkward), std::end(awkward));
    texts.insert(texts.end(), {"日+|本[a-f]é", "(p|q)*p[^q]", "\\w\\W\\s", "[acegikmoqsuwy02468ACEGIKMOQSUWY]p"});
    for (int i = 0; i < 100; ++i)
        texts.push_back(reference::print_standard(*reference::random_tree(random, 1 + i % 20), &random));
    for (const std::string& text : texts)
        for (AutomatonKind kind : {AutomatonKind::epsilon_nfa, AutomatonKind::nfa, AutomatonKind::minimal_dfa}) {
            const std::string table = render(convert(Pattern(text), kind), Format::table, titled(text));
            SCOPED_TRACE(table);
            const std::vector<std::string> lines = lines_of(table);
            ASSERT_GE(lines.size(), 6u);
            // The separators of every row stand where the crosses of the rule stand.
            const std::string& rule = lines[4];
            std::vector<std::size_t> crosses;
            for (std::size_t i = 0; i < rule.size(); ++i)
                if (rule[i] == '+') crosses.push_back(i);
            for (std::size_t y = 3; y < lines.size() && !lines[y].empty(); ++y) {
                if (y == 4) continue;
                std::vector<bool> bar;
                for (char32_t symbol : decode_utf8(lines[y])) {
                    bar.push_back(symbol == U'|');
                    if (display_width(symbol) == 2) bar.push_back(false);
                }
                for (std::size_t cross : crosses) {
                    ASSERT_LT(cross, bar.size());
                    ASSERT_TRUE(bar[cross]);
                }
            }
        }
}

TEST(Table, LongSetsMoveOutOfTheWay) {
    const std::string table = render(convert(Pattern("[acegikmoqsuwyACEGIK02468]p"), AutomatonKind::minimal_dfa), Format::table);
    EXPECT_NE(table.find("| set 1 |"), std::string::npos) << table;
    EXPECT_NE(table.find("set 1 = [02468ACEGIKacegikmoqsuwy]\n"), std::string::npos) << table;
    // Many targets of one state go over several lines.
    const std::string crowded = render(convert(Pattern("(p?){40}"), AutomatonKind::nfa), Format::table);
    for (const std::string& line : lines_of(crowded))
        if (line.find('{') != std::string::npos) { EXPECT_LE(line.size(), 60u); }
}

TEST(Dot, IsWellFormed) {
    std::vector<std::string> texts(std::begin(awkward), std::end(awkward));
    texts.insert(texts.end(), {"(p|q)*p", "()", "[^\\d\\D]"});
    for (const std::string& text : texts)
        for (AutomatonKind kind :
             {AutomatonKind::epsilon_nfa, AutomatonKind::nfa, AutomatonKind::dfa, AutomatonKind::minimal_dfa}) {
            const Automaton automaton = convert(Pattern(text), kind);
            const std::string dot = render(automaton, Format::dot, titled(text));
            SCOPED_TRACE(dot);
            EXPECT_NE(dot.find("rankdir=LR"), std::string::npos);
            EXPECT_NE(dot.find("entry -> s0;"), std::string::npos);
            // One edge per pair of states.
            std::size_t pairs = 1; // the arrow into the start
            for (StateId state = 0; state < automaton.state_count(); ++state) {
                std::vector<StateId> targets;
                for (Edge edge : automaton.edges(state)) targets.push_back(edge.to);
                std::sort(targets.begin(), targets.end());
                pairs += static_cast<std::size_t>(std::unique(targets.begin(), targets.end()) - targets.begin());
            }
            EXPECT_EQ(check_dot(dot), pairs);
        }
}

TEST(Dot, CombinesTheSymbolsOfAnEdge) {
    const std::string dot = render(convert(Pattern("(p|q)r"), AutomatonKind::dfa), Format::dot);
    EXPECT_NE(dot.find("s0 -> s1 [label=\"p, q\"];"), std::string::npos) << dot;
    EXPECT_NE(dot.find("s2 [label=\"2\", shape=doublecircle];"), std::string::npos) << dot;
}

TEST(Dot, SaysWhatIsLeftOut) {
    const auto drawing = [](const char* text, bool full) {
        const Automaton automaton = convert(Pattern(text), AutomatonKind::minimal_dfa);
        return render(full ? complete(automaton) : automaton, Format::dot);
    };
    EXPECT_NE(drawing("p", false).find("// The dead state is left out"), std::string::npos);
    EXPECT_EQ(drawing("p", true).find("dead state"), std::string::npos);
    // "any other" than what? The symbols on the arrows, and those named here.
    EXPECT_NE(drawing("[^p]", false).find("no transition on: p\\l"), std::string::npos) << drawing("[^p]", false);
    EXPECT_EQ(drawing("[^p]|p", false).find("no transition on"), std::string::npos);
    EXPECT_EQ(drawing("p", false).find("no transition on"), std::string::npos);
}

TEST(Dot, LongSetsAreExplainedOnce) {
    std::string set = "[";
    for (char32_t symbol = 0x4E00; symbol < 0x4E00 + 600; symbol += 2) set += encode_utf8({&symbol, 1});
    set += "]";
    const std::string dot = render(convert(Pattern(set + "{50}"), AutomatonKind::minimal_dfa), Format::dot);
    EXPECT_LT(dot.size(), 50 * set.size() / 5);
    EXPECT_NE(dot.find("s0 -> s1 [label=\"set 1\"];"), std::string::npos) << dot;
    EXPECT_EQ(dot.find("set 1 = ["), dot.rfind("set 1 = ["));
    check_dot(dot);
    // Nothing is lost at the ends of the lines.
    std::string legend = dot.substr(dot.find("set 1 = ") + 8);
    legend.resize(legend.find("\";"));
    for (std::size_t at; (at = legend.find("\\l")) != std::string::npos;) legend.erase(at, 2);
    EXPECT_EQ(legend, set);
}

TEST(Render, DoesNotDependOnTheSettingsOfTheStream) {
    struct Grouped : std::numpunct<char> {
        char do_thousands_sep() const override { return '.'; }
        std::string do_grouping() const override { return "\1"; }
    };
    const Automaton automaton = convert(Pattern("p{20}|ä"), AutomatonKind::minimal_dfa);
    for (Format format : {Format::table, Format::dot, Format::json, Format::plain}) {
        std::ostringstream out;
        out.imbue(std::locale(std::locale::classic(), new Grouped)); // the locale takes care of the object
        out << std::hex << std::showbase << std::setfill('_') << std::setw(9);
        render(out, automaton, format, titled("p{20}|ä"));
        EXPECT_EQ(out.str(), render(automaton, format, titled("p{20}|ä")));
        // The settings themselves stay.
        out.str("");
        out << std::setw(0) << 255;
        EXPECT_EQ(out.str(), "0xf.f");
    }
}

TEST(Render, WritesNothingIfTheTitleIsNotUtf8) {
    const Automaton automaton = convert(Pattern("p"), AutomatonKind::minimal_dfa);
    for (Format format : {Format::table, Format::dot, Format::json}) {
        std::ostringstream out;
        EXPECT_THROW(render(out, automaton, format, titled("p\xFF")), Error);
        EXPECT_TRUE(out.str().empty()) << out.str();
    }
}

TEST(Render, ReportsAFullDevice) {
    struct Full : std::streambuf {
        int overflow(int) override { return traits_type::eof(); }
    } device;
    std::ostream out(&device);
    render(out, convert(Pattern("p"), AutomatonKind::minimal_dfa), Format::table);
    EXPECT_TRUE(out.bad());
}

#ifdef REGAUTO_DOT
TEST(Dot, GraphvizReadsItAndShowsTheLabels) {
    const ScratchFile input(".dot");
    const ScratchFile picture(".svg");
    const ScratchFile messages(".err");
    const auto draw = [&](const std::string& text, AutomatonKind kind) {
        std::ofstream(input.name(), std::ios::binary) << render(convert(Pattern(text), kind), Format::dot, titled(text));
        const std::string command = std::string(REGAUTO_DOT) + " -Tsvg \"" + input.name() + "\" -o \"" +
                                    picture.name() + "\" 2> \"" + messages.name() + "\"";
        EXPECT_EQ(std::system(command.c_str()), 0) << text;
        std::ifstream errors(messages.name());
        std::string message;
        std::getline(errors, message);
        // Missing fonts are a matter of the system, everything else is about the file.
        EXPECT_TRUE(message.empty() || message.find("ont") != std::string::npos) << text << ": " << message;
        std::ifstream svg(picture.name(), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(svg), {});
    };
    for (const char* text : awkward) draw(text, AutomatonKind::minimal_dfa);
    // The labels in the picture are the symbols, after the escapes of SVG.
    EXPECT_NE(draw("\"", AutomatonKind::dfa).find(">&quot;</text>"), std::string::npos);
    EXPECT_NE(draw("\\\\", AutomatonKind::dfa).find(">\\</text>"), std::string::npos);
    EXPECT_NE(draw("\\n", AutomatonKind::dfa).find(">\\n</text>"), std::string::npos);
    EXPECT_NE(draw("&lt;", AutomatonKind::dfa).find("DFA of &amp;lt;</text>"), std::string::npos);
    EXPECT_NE(draw("[^\"]", AutomatonKind::dfa).find(">no transition on: &quot;</text>"), std::string::npos);
    EXPECT_NE(draw("[acegikmoqsuwyACEGIKMOQ\\\\]", AutomatonKind::dfa).find(">set 1 = [ACEGIKMOQ\\\\acegikmoqsuwy]</text>"),
              std::string::npos);
}
#endif

TEST(JsonOutput, CarriesTheWholeAutomaton) {
    std::vector<std::string> texts(std::begin(awkward), std::end(awkward));
    texts.insert(texts.end(), {"(p|q)*p[^q]", "()", "[^\\d\\D]"});
    for (const std::string& text : texts)
        for (AutomatonKind kind : {AutomatonKind::epsilon_nfa, AutomatonKind::minimal_dfa}) {
            const Automaton automaton = convert(Pattern(text), kind);
            const std::string output = render(automaton, Format::json, titled(text));
            SCOPED_TRACE(output);
            const Json json = JsonReader(output).read_all();
            EXPECT_EQ(json["kind"].text, name(kind));
            EXPECT_EQ(json["expression"].text, text);
            EXPECT_EQ(json["states"].number(), automaton.state_count());

            // Build the automaton again from the file alone.
            const auto ranges = [](const Json& list) {
                std::vector<SymbolRange> result;
                for (const Json& range : list.items)
                    result.push_back({static_cast<char32_t>(range.items[0].number()),
                                      static_cast<char32_t>(range.items[1].number())});
                return SymbolSet(result);
            };
            std::vector<SymbolSet> classes;
            for (const Json& item : json["classes"].items) {
                EXPECT_EQ(item["id"].number(), classes.size());
                classes.push_back(ranges(item["symbols"]));
            }
            const Alphabet alphabet(ranges(json["alphabet"]), classes);
            EXPECT_EQ(alphabet, automaton.alphabet());
            std::vector<StateId> accepting;
            for (const Json& state : json["accepting"].items) accepting.push_back(static_cast<StateId>(state.number()));
            EXPECT_EQ(accepting, automaton.accepting_states());
            std::size_t count = 0;
            for (const Json& item : json["transitions"].items) {
                const auto from = static_cast<StateId>(item["from"].number());
                const ClassId on = item["class"].text == "null" ? epsilon : static_cast<ClassId>(item["class"].number());
                const Edge edge{on, static_cast<StateId>(item["to"].number())};
                const EdgeList edges = automaton.edges(from);
                EXPECT_TRUE(std::find(edges.begin(), edges.end(), edge) != edges.end());
                ++count;
            }
            EXPECT_EQ(count, automaton.transition_count());
        }
}

TEST(Plain, HasTheDocumentedLines) {
    EXPECT_EQ(render(convert(Pattern("xy*|z"), AutomatonKind::minimal_dfa), Format::plain),
              "3\n1 2 3 \n3\nx y z \n1\n2\n2 3 \n3\n1 x 2\n1 z 3\n2 y 2\n");
    EXPECT_EQ(render(convert(Pattern("()"), AutomatonKind::dfa), Format::plain), "1\n1 \n0\n\n1\n1\n1 \n0\n");
    EXPECT_EQ(render(convert(Pattern("[^p]", over("p")), AutomatonKind::minimal_dfa), Format::plain),
              "1\n1 \n0\n\n1\n0\n\n0\n");
}

TEST(Plain, WritesOneLinePerSymbolInOrder) {
    // k and m belong to one class, l to another: the lines still follow the order of the symbols.
    EXPECT_EQ(render(convert(Pattern("[km]|ll"), AutomatonKind::minimal_dfa), Format::plain),
              "3\n1 2 3 \n3\nk l m \n1\n1\n2 \n4\n1 k 2\n1 l 3\n1 m 2\n3 l 2\n");
    EXPECT_EQ(render(convert(Pattern("\\s"), AutomatonKind::minimal_dfa), Format::plain),
              "2\n1 2 \n6\n\\x09 \\x0A \\x0B \\x0C \\x0D \\x20 \n1\n1\n2 \n6\n1 \\x09 2\n1 \\x0A 2\n1 \\x0B 2\n"
              "1 \\x0C 2\n1 \\x0D 2\n1 \\x20 2\n");
}

TEST(Plain, NeverShowsADeadState) {
    const Automaton automaton = convert(Pattern("p(q|r)", over("p-r")), AutomatonKind::minimal_dfa);
    EXPECT_EQ(render(complete(automaton), Format::plain), render(automaton, Format::plain));
    const Automaton nothing = convert(Pattern("[^p]", over("p")), AutomatonKind::minimal_dfa);
    EXPECT_EQ(render(complete(nothing), Format::plain), render(nothing, Format::plain));
}

TEST(Plain, RefusesWhatItCannotShow) {
    const auto kind_of_error = [](const Automaton& automaton) {
        std::ostringstream out;
        try {
            render(out, automaton, Format::plain);
        } catch (const Error& error) {
            EXPECT_TRUE(out.str().empty());
            return error.kind();
        }
        return ErrorKind::invalid_utf8;
    };
    EXPECT_EQ(kind_of_error(convert(Pattern(".p"), AutomatonKind::dfa)), ErrorKind::alphabet_too_large);
    EXPECT_EQ(kind_of_error(convert(Pattern("p"), AutomatonKind::nfa)), ErrorKind::unsuitable_automaton);
    // Restricted to a small alphabet the same expression is fine.
    EXPECT_NO_THROW(render(convert(Pattern(".p", over("a-z")), AutomatonKind::dfa), Format::plain));
}

// Reads the format back and compares the languages.
TEST(Plain, CanBeReadBack) {
    std::mt19937 random(15);
    const std::vector<std::u32string> words = reference::all_words(2, 5);
    for (int round = 0; round < 300; ++round) {
        const reference::TreePtr tree = reference::random_tree(random, 1 + round % 14);
        const std::string text = reference::print_standard(*tree, &random);
        const std::string output = render(convert(Pattern(text, over("pq")), AutomatonKind::dfa), Format::plain);
        SCOPED_TRACE(text + "\n" + output);
        std::istringstream in(output);
        std::size_t states = 0, symbols = 0, start = 0, accepting = 0, transitions = 0;
        in >> states;
        for (std::size_t i = 1, number = 0; i <= states; ++i) {
            in >> number;
            ASSERT_EQ(number, i);
        }
        std::string symbol;
        in >> symbols;
        for (std::size_t i = 0; i < symbols; ++i) in >> symbol;
        in >> start >> accepting;
        std::vector<bool> accepts(states + 1, false);
        for (std::size_t i = 0, number = 0; i < accepting; ++i) {
            in >> number;
            accepts.at(number) = true;
        }
        std::map<std::pair<std::size_t, char32_t>, std::size_t> next;
        in >> transitions;
        for (std::size_t i = 0; i < transitions; ++i) {
            std::size_t from = 0, to = 0;
            in >> from >> symbol >> to;
            next[{from, decode_utf8(symbol).at(0)}] = to;
        }
        ASSERT_TRUE(in);
        ASSERT_FALSE(in >> symbol);
        for (const std::u32string& word : words) {
            std::size_t state = start;
            for (char32_t letter : word) {
                const auto found = next.find({state, letter});
                state = found == next.end() ? 0 : found->second;
            }
            ASSERT_EQ(accepts[state], reference::matches(*tree, word)) << quote_word(word);
        }
    }
}
