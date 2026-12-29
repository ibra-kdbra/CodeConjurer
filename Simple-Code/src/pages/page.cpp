#include "pages/page.hpp"

#include <algorithm>
#include <cmath>
#include <random>

#include "core/number.hpp"

namespace algo {

Outcome Page::run(const std::string& operation, const std::vector<Argument>& arguments) {
    Outcome outcome = execute(operation, arguments);
    if (outcome.done) ++operationCount_;
    return outcome;
}

Outcome Page::choose(std::size_t value) {
    const std::optional<Choice> known = choice();
    if (!known || value >= known->values.size()) return Outcome::refused("there is no such choice");
    Outcome outcome = applyChoice(value);
    if (outcome.done) ++operationCount_;
    return outcome;
}

Outcome Page::setNotes(const std::string& text) {
    Outcome outcome = applyNotes(text);
    if (outcome.done) ++operationCount_;
    return outcome;
}

Outcome Page::applyNotes(const std::string&) { return Outcome::refused("this page has no notes"); }
Outcome Page::applyChoice(std::size_t) { return Outcome::refused("there is nothing to choose on this page"); }
std::optional<Outcome> Page::press(int) { return std::nullopt; }
std::optional<Outcome> Page::turn(int, int) { return std::nullopt; }
std::optional<Outcome> Page::key(Key) { return std::nullopt; }
std::optional<Outcome> Page::digit(int) { return std::nullopt; }

std::string quote(const std::string& text) {
    // Cut at the beginning of a character, not inside.
    std::size_t end = std::min<std::size_t>(text.size(), 40);
    while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
    return "\"" + text.substr(0, end) + (end < text.size() ? "...\"" : "\"");
}

namespace {

std::string trimmed(const std::string& text) {
    const std::size_t begin = text.find_first_not_of(" \t\r\n\v\f");
    if (begin == std::string::npos) return "";
    return text.substr(begin, text.find_last_not_of(" \t\r\n\v\f") - begin + 1);
}

std::string numberProblem(const std::string& text, std::int64_t& value) {
    switch (parseNumber(text, value)) {
    case NumberState::Good: return "";
    case NumberState::OutOfRange: return quote(text) + " has more than 64 bits";
    case NumberState::NotANumber: break;
    }
    return quote(text) + " is not a whole number";
}

} // namespace

bool parseValues(const std::string& text, std::vector<std::int64_t>& values, std::string& error) {
    values.clear();
    std::string part;
    bool commaBefore = false; // a comma without a value behind it is a slip
    const auto finish = [&] {
        if (part.empty()) return true;
        std::int64_t value = 0;
        error = numberProblem(part, value);
        part.clear();
        commaBefore = false;
        if (!error.empty()) return false;
        values.push_back(value);
        return true;
    };
    for (const char c : text) {
        const bool space = c == ' ' || (c >= '\t' && c <= '\r');
        if (!space && c != ',') {
            part += c;
            continue;
        }
        if (!finish()) return false;
        if (c != ',') continue;
        if (commaBefore || values.empty()) {
            error = "a value is missing in front of a comma";
            return false;
        }
        commaBefore = true;
    }
    if (!finish()) return false;
    if (commaBefore) error = "a value is missing behind the last comma";
    else if (values.empty()) error = "enter a whole number first";
    else if (values.size() > kMostElements) error = "these are too many values";
    else return true;
    return false;
}

bool parseValue(const std::string& text, std::int64_t& value, std::string& error) {
    const std::string clean = trimmed(text);
    error = clean.empty() ? "enter a whole number first" : numberProblem(clean, value);
    return error.empty();
}

std::string plural(std::size_t count, const std::string& noun) {
    return std::to_string(count) + " " + noun + (count == 1 ? "" : "s");
}

std::string valueText(const std::vector<std::int64_t>& values, std::size_t most) {
    std::string text;
    for (std::size_t i = 0; i < values.size() && i < most; ++i)
        text += (i > 0 ? ", " : "") + std::to_string(values[i]);
    if (values.size() > most) text += ", ... (" + std::to_string(values.size()) + " values)";
    return text;
}

// -- Animations and drawings -------------------------------------------------------------

Animation animate(std::vector<Frame> frames) {
    const auto all = std::make_shared<std::vector<Frame>>(std::move(frames));
    return {all->size(), [all](std::size_t i) { return (*all)[i]; }};
}

Animation walk(std::shared_ptr<const Picture> picture, std::vector<int> nodes,
               std::function<std::string(std::size_t)> caption) {
    const std::size_t size = nodes.size();
    return {size, [picture = std::move(picture), nodes = std::move(nodes), caption = std::move(caption)](std::size_t i) {
                Frame frame{picture, {}, caption(i)};
                for (std::size_t k = 0; k < i; ++k)
                    frame.marks.push_back({nodes[k], Mark::Visited, std::to_string(k + 1)});
                frame.marks.push_back({nodes[i], Mark::Current, std::to_string(i + 1)});
                return frame;
            }};
}

void placeRow(Picture& picture, std::vector<PictureNode> nodes, double top, bool arrows, double leastWidth) {
    constexpr double rowHeight = 84;
    const double gap = arrows ? 34 : 0;
    double total = 0;
    for (const PictureNode& node : nodes) total += node.width + gap;
    const double widest = std::max(leastWidth, std::sqrt(total * rowHeight * 1.8));
    double x = 0;
    double y = top;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        PictureNode& node = nodes[i];
        const bool newRow = i > 0 && x + node.width > widest;
        if (newRow) {
            x = 0;
            y += rowHeight;
        }
        node.x = x + node.width / 2;
        node.y = y + node.height / 2;
        x += node.width + gap;
        if (arrows && i > 0)
            picture.links.push_back({nodes[i - 1].id, node.id, newRow ? LinkShape::Bend : LinkShape::Arrow});
    }
    picture.nodes.insert(picture.nodes.end(), nodes.begin(), nodes.end());
}

PictureNode valueNode(const TextWidth& width, const Entry& entry, Shape shape) {
    PictureNode node;
    node.id = entry.id;
    node.shape = shape;
    node.text = std::to_string(entry.value);
    node.tip = node.text;
    node.width = nodeWidth(width, node.text);
    node.height = kNodeHeight;
    return node;
}

std::vector<std::int64_t> randomValues(std::uint64_t seed, std::size_t count, bool negative) {
    std::mt19937_64 engine(seed);
    std::vector<std::int64_t> values(count);
    for (std::int64_t& value : values)
        value = negative ? static_cast<std::int64_t>(engine() % 199) - 99 : static_cast<std::int64_t>(engine() % 99) + 1;
    return values;
}

// -- Files -------------------------------------------------------------------------------

namespace {

const std::vector<std::pair<std::string, std::string>>& kindsAndTitles() {
    static const std::vector<std::pair<std::string, std::string>> all{
        {"linked-list", "Linked list"},   {"stack", "Stack"},
        {"ring-queue", "Ring queue"},     {"heap", "Heap"},
        {"search-tree", "Search tree"},   {"trie", "Trie"},
        {"two-stacks", "Queue from two stacks"}, {"binary-tree", "Binary tree"},
        {"four-wheels", "Four wheels"}};
    return all;
}

const std::string kSignature = "# algoview ";

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines(1);
    const std::size_t begin = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0; // byte order mark
    for (std::size_t i = begin; i < text.size(); ++i) {
        // CR LF, LF and a single CR all end a line.
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') continue;
        if (text[i] == '\n' || text[i] == '\r') lines.emplace_back();
        else lines.back() += text[i];
    }
    if (lines.back().empty()) lines.pop_back();
    return lines;
}

} // namespace

const std::string* FileContent::setting(const std::string& name) const {
    for (const auto& [key, value] : settings)
        if (key == name) return &value;
    return nullptr;
}

std::string titleOfKind(const std::string& kind) {
    for (const auto& [name, title] : kindsAndTitles())
        if (name == kind) return title;
    return "";
}

const std::vector<std::string>& allKinds() {
    static const std::vector<std::string> kinds = [] {
        std::vector<std::string> names;
        for (const auto& entry : kindsAndTitles()) names.push_back(entry.first);
        return names;
    }();
    return kinds;
}

std::string kindOfFile(const std::string& text) {
    const std::vector<std::string> lines = splitLines(text);
    if (lines.empty() || lines[0].compare(0, kSignature.size(), kSignature) != 0) return "";
    const std::string rest = trimmed(lines[0].substr(kSignature.size()));
    const std::size_t space = rest.find(' ');
    return space == std::string::npos ? "" : trimmed(rest.substr(space));
}

std::string firstLineProblem(const std::string& text) {
    const std::vector<std::string> lines = splitLines(text);
    if (lines.empty() || lines[0].compare(0, kSignature.size(), kSignature) != 0) return "";
    if (trimmed(lines[0].substr(kSignature.size())).compare(0, 2, "1 ") != 0)
        return "this file has a version that is not known here: " + quote(trimmed(lines[0]));
    const std::string kind = kindOfFile(text);
    if (titleOfKind(kind).empty()) return "this file holds a structure that is not known here: " + quote(kind);
    return "";
}

std::string guessKind(const std::string& text) {
    const std::string kind = kindOfFile(text);
    if (!kind.empty()) return kind;
    for (const std::string& line : splitLines(text))
        if (trimmed(line) == "DATA:") return "linked-list";
    return "binary-tree";
}

std::string writeFile(const std::string& kind, const std::vector<std::pair<std::string, std::string>>& settings,
                      const std::string& data) {
    std::string text = kSignature + "1 " + kind + "\n";
    for (const auto& [name, value] : settings) text += name + ": " + value + "\n";
    return text + "DATA:\n" + data + "\n";
}

static void offerSwitch(const std::string& kind, Outcome& problem) {
    problem = Outcome::refused("this file holds another structure: " + titleOfKind(kind));
    Offer offer;
    offer.title = "Open it on the page \"" + titleOfKind(kind) + "\"";
    offer.page = kind;
    problem.offer = offer;
}

std::optional<FileContent> readFile(const std::string& text, const std::string& kind, Outcome& problem) {
    const std::vector<std::string> lines = splitLines(text);
    const auto fail = [&](const std::string& message) {
        problem = Outcome::refused(message);
        return std::nullopt;
    };
    if (const std::string wrong = firstLineProblem(text); !wrong.empty()) return fail(wrong);
    FileContent content;
    content.kind = kindOfFile(text);
    const bool named = !content.kind.empty();
    if (!named) content.kind = "linked-list";

    // This comes first: the other kind may have another form.
    if (named && content.kind != kind) {
        offerSwitch(content.kind, problem);
        return std::nullopt;
    }
    bool inData = false;
    for (std::size_t i = named ? 1 : 0; i < lines.size(); ++i) {
        const std::string line = trimmed(lines[i]);
        // In a plain list every line with # is a comment. In a file of a page a space has to follow,
        // because a word in a trie can begin with # as well.
        if (line.empty() || (line[0] == '#' && (!named || line.compare(0, 2, "# ") == 0))) continue;
        if (inData) {
            content.data.push_back({i + 1, line});
        } else if (line == "DATA:") {
            inData = true;
        } else {
            const std::size_t colon = line.find(':');
            if (!named || colon == std::string::npos)
                return fail("line " + std::to_string(i + 1) + ": " + quote(line) + " stands before the line DATA:");
            content.settings.push_back({trimmed(line.substr(0, colon)), trimmed(line.substr(colon + 1))});
        }
    }
    if (!inData) return fail("this is no file of this program: the line DATA: is missing");
    // An empty structure is only believed if the file says what it is.
    if (!named && content.data.empty()) return fail("there are no numbers behind the line DATA:");
    if (content.kind != kind) {
        offerSwitch(content.kind, problem);
        return std::nullopt;
    }
    return content;
}

bool readNumbers(const FileContent& content, std::vector<std::int64_t>& values, Outcome& problem) {
    values.clear();
    for (const auto& [number, line] : content.data) {
        std::size_t at = 0;
        while (at < line.size()) {
            const std::size_t comma = std::min(line.find(',', at), line.size());
            const std::string part = trimmed(line.substr(at, comma - at));
            std::int64_t value = 0;
            const std::string error = part.empty() ? "a value is missing" : numberProblem(part, value);
            if (!error.empty()) {
                problem = Outcome::refused("line " + std::to_string(number) + ": " + error);
                return false;
            }
            values.push_back(value);
            if (values.size() > kMostElements) {
                problem = Outcome::refused("this file has more than " + std::to_string(kMostElements) + " values");
                return false;
            }
            at = comma + 1; // one comma at the end of a line does no harm
        }
    }
    return true;
}

std::vector<std::unique_ptr<Page>> makeAllPages(const TextWidth& width, const FoldCase& fold) {
    std::vector<std::unique_ptr<Page>> pages;
    pages.push_back(makeLinkedListPage(width));
    pages.push_back(makeStackPage(width));
    pages.push_back(makeRingQueuePage(width));
    pages.push_back(makeHeapPage(width));
    pages.push_back(makeSearchTreePage(width));
    pages.push_back(makeTriePage(width, fold));
    pages.push_back(makeTwoStacksPage(width));
    pages.push_back(makeBinaryTreePage(width));
    pages.push_back(makeWheelsPage(width));
    return pages;
}

} // namespace algo
