#include "core/overlay.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>

namespace marble {
namespace {

// The letters are drawn with strokes. Coordinates: base line 0, small letters 4, capital letters 6 high.
// Strokes are separated by ';'. A stroke that starts with '~' is rounded off at its corners.
struct Drawing {
    char32_t letter;
    double width;
    const char* strokes;
};

constexpr double capital = 6;
constexpr double letterGap = 1.5;

const Drawing drawings[] = {
    {' ', 1.8, ""},
    {'!', 0.8, "0.4,6 0.4,1.8;0.4,0 0.4,0"},
    {'"', 1.8, "0.3,6 0.3,4.4;1.5,6 1.5,4.4"},
    {'#', 4.4, "1,0.3 1.6,5.7;2.8,0.3 3.4,5.7;0,2 4.1,2;0.3,4 4.4,4"},
    {'$', 4, "~3.9,4.8 3.2,5.5 0.3,5.6 0.2,3.2 3.9,3 3.9,0.4 0.7,0.4 0,1.1;2,6.7 2,-0.7"},
    {'%', 4.6, "0.4,0 4.2,6;~1,6 0,6 0,4.2 1.9,4.2 1.9,6 1,6;~3.6,1.8 2.7,1.8 2.7,0 4.6,0 4.6,1.8 3.6,1.8"},
    {'&', 4.4, "~4.4,0 1,3.7 0.5,5.2 1.4,6 2.5,5.6 2.2,4 0,2.3 0,0 2.8,-0.2 4.2,2.4"},
    {'\'', 0.6, "0.3,6 0.3,4.4"},
    {'(', 1.5, "~1.5,6.8 0,4.8 0,1 1.5,-1"},
    {')', 1.5, "~0,6.8 1.5,4.8 1.5,1 0,-1"},
    {'*', 3, "1.5,5.7 1.5,2.5;0.1,4.9 2.9,3.3;2.9,4.9 0.1,3.3"},
    {'+', 3.6, "1.8,4.4 1.8,0.8;0,2.6 3.6,2.6"},
    {',', 0.8, "0.6,0.1 0.1,-1.2"},
    {'-', 2.4, "0.1,2.6 2.3,2.6"},
    {'.', 0.8, "0.4,0 0.4,0"},
    {'/', 2.8, "0,-0.8 2.8,6.6"},
    {'0', 4, "~2,6 0,6 0,0 4,0 4,6 2,6"},
    {'1', 4, "0.6,4.7 2.2,6 2.2,0"},
    {'2', 4, "~0.1,4.5 0.2,6 3.9,6.1 3.9,3.7 1.2,1.5 0,0;0,0 4,0"},
    {'3', 4, "~0.2,5.3 0.8,6 3.7,6 3.7,3.2 1.4,3.2;~1.4,3.2 4,3.2 4,0 0.8,0 0,0.8"},
    {'4', 4, "3.1,0 3.1,6 0,1.8 4,1.8"},
    {'5', 4, "3.7,6 0.6,6 0.3,3.2;~0.3,3.2 1.4,3.9 4,3.8 4,0 0.8,0 0,0.7"},
    {'6', 4, "~3.6,5.5 2.6,6.2 0,5.4 0,0 4,0 4,3.6 0.7,3.6 0,2"},
    {'7', 4, "0,6 4,6 1.4,0"},
    {'8', 4, "~2,3.2 0.3,3.2 0.3,6 3.7,6 3.7,3.2 2,3.2;~2,3.2 0,3.2 0,0 4,0 4,3.2 2,3.2"},
    {'9', 4, "~0.4,0.5 1.4,-0.2 4,0.6 4,6 0,6 0,2.4 3.3,2.4 4,4"},
    {':', 0.8, "0.4,3.7 0.4,3.7;0.4,0.4 0.4,0.4"},
    {';', 0.8, "0.5,3.7 0.5,3.7;0.6,0.3 0.1,-1"},
    {'<', 3.2, "3.2,4.8 0,2.6 3.2,0.4"},
    {'=', 3.4, "0,3.5 3.4,3.5;0,1.7 3.4,1.7"},
    {'>', 3.2, "0,4.8 3.2,2.6 0,0.4"},
    {'?', 3.6, "~0,4.9 0.3,6 3.6,6 3.6,3.8 1.7,3.1 1.7,1.8;1.7,0 1.7,0"},
    {'@', 5, "~3.3,1.8 1.4,1.2 1.4,4.2 3.4,4.2 3.3,1.4 4.8,1.4 5,5 3.6,6.2 0.4,6.2 0,3 0.3,-0.6 3,-0.8 4,-0.4"},
    {'A', 4.4, "0,0 2.2,6 4.4,0;0.75,2 3.65,2"},
    {'B', 4, "0,0 0,6;~0,6 2.2,6 3.7,6 3.7,3.2 2.2,3.2 0,3.2;~0,3.2 2.2,3.2 4,3.2 4,0 2.2,0 0,0"},
    {'C', 4.2, "~4.2,4.9 3.4,6 0,6.1 0,-0.1 3.4,0 4.2,1.1"},
    {'D', 4.2, "0,0 0,6;~0,6 1.8,6 4.2,5.9 4.2,0.1 1.8,0 0,0"},
    {'E', 3.6, "3.6,6 0,6 0,0 3.6,0;0,3.2 3,3.2"},
    {'F', 3.5, "3.5,6 0,6 0,0;0,3.1 2.9,3.1"},
    {'G', 4.4, "~4.2,4.9 3.4,6 0,6.1 0,-0.1 4.4,0 4.4,2.7;4.4,2.7 2.6,2.7"},
    {'H', 4.2, "0,0 0,6;4.2,0 4.2,6;0,3.1 4.2,3.1"},
    {'I', 0.6, "0.3,0 0.3,6"},
    {'J', 3, "~3,6 3,2 2.9,0 0.5,-0.1 0,1.3"},
    {'K', 4.1, "0,0 0,6;4,6 0,2.4;1.4,3.7 4.1,0"},
    {'L', 3.4, "0,6 0,0 3.4,0"},
    {'M', 5, "0,0 0,6 2.5,1.8 5,6 5,0"},
    {'N', 4.3, "0,0 0,6 4.3,0 4.3,6"},
    {'O', 4.8, "~2.4,6 0,6 0,0 4.8,0 4.8,6 2.4,6"},
    {'P', 3.9, "0,0 0,6;~0,6 2.2,6 3.9,6 3.9,2.9 2.2,2.9 0,2.9"},
    {'Q', 4.8, "~2.4,6 0,6 0,0 4.8,0 4.8,6 2.4,6;3,1.6 4.8,-0.4"},
    {'R', 4.1, "0,0 0,6;~0,6 2.2,6 3.9,6 3.9,3 2.2,3 0,3;2,3 4.1,0"},
    {'S', 4, "~3.8,4.9 3.2,6 0.2,6.1 0.1,3.3 3.9,3 4,0 0.7,-0.1 0,1.1"},
    {'T', 4.2, "0,6 4.2,6;2.1,6 2.1,0"},
    {'U', 4.3, "~0,6 0,2 0.1,0 4.2,0 4.3,2 4.3,6"},
    {'V', 4.4, "0,6 2.2,0 4.4,6"},
    {'W', 6, "0,6 1.5,0 3,4.6 4.5,0 6,6"},
    {'X', 4.2, "0,6 4.2,0;4.2,6 0,0"},
    {'Y', 4.2, "0,6 2.1,3 4.2,6;2.1,3 2.1,0"},
    {'Z', 4.1, "0.1,6 4.1,6 0,0 4.1,0"},
    {'[', 1.4, "1.4,6.7 0,6.7 0,-0.9 1.4,-0.9"},
    {'\\', 2.8, "0,6.6 2.8,-0.8"},
    {']', 1.4, "0,6.7 1.4,6.7 1.4,-0.9 0,-0.9"},
    {'^', 3, "0.2,4.4 1.5,6 2.8,4.4"},
    {'_', 4, "0,-0.8 4,-0.8"},
    {'`', 1.2, "0.1,6 1.1,4.8"},
    {'a', 3.3, "~0.4,3.4 1,4 3.3,4.1 3.3,2.6;3.3,2.8 3.3,0;~3.3,2.4 0,2.6 0,0 2.2,-0.1 3.3,1.2"},
    {'b', 3.5, "0,0 0,6;~0,2.6 0.8,4 3.5,4.1 3.5,-0.1 0.8,0 0,1.4"},
    {'c', 3.1, "~3.1,3.3 2.6,4 0,4.1 0,-0.1 2.6,0 3.1,0.7"},
    {'d', 3.5, "3.5,0 3.5,6;~3.5,2.6 2.7,4 0,4.1 0,-0.1 2.7,0 3.5,1.4"},
    {'e', 3.4, "~0.1,2.1 3.4,2.1 3.4,4 0,4.2 0,-0.1 2.6,0 3.2,0.6"},
    {'f', 2.3, "~2.3,5.9 0.8,6.2 0.8,4.6;0.8,4.8 0.8,0;0,4 2.1,4"},
    {'g', 3.5, "~3.5,4 3.5,0 3.4,-2 0.6,-2 0.2,-1.3;~3.5,2.6 2.7,4 0,4.1 0,-0.1 2.7,0 3.5,1.4"},
    {'h', 3.3, "0,0 0,6;~0,2.4 0.8,4 3.3,4.1 3.3,2.2;3.3,2.4 3.3,0"},
    {'i', 0.6, "0.3,0 0.3,4;0.3,5.7 0.3,5.7"},
    {'j', 1.4, "~1.1,4 1.1,-0.6 0.9,-2 0,-1.9;1.1,5.7 1.1,5.7"},
    {'k', 3.2, "0,0 0,6;3,4 0,1.4;1.1,2.3 3.2,0"},
    {'l', 1.1, "~0.3,6 0.3,1 0.4,0 1.1,0"},
    {'m', 5.4, "0,0 0,4;~0,2.4 0.6,4 2.7,4.1 2.7,2.2;2.7,2.4 2.7,0;~2.7,2.4 3.3,4 5.4,4.1 5.4,2.2;5.4,2.4 5.4,0"},
    {'n', 3.3, "0,0 0,4;~0,2.4 0.8,4 3.3,4.1 3.3,2.2;3.3,2.4 3.3,0"},
    {'o', 3.6, "~1.8,4 0,4 0,0 3.6,0 3.6,4 1.8,4"},
    {'p', 3.5, "0,-2 0,4;~0,2.6 0.8,4 3.5,4.1 3.5,-0.1 0.8,0 0,1.4"},
    {'q', 3.5, "3.5,-2 3.5,4;~3.5,2.6 2.7,4 0,4.1 0,-0.1 2.7,0 3.5,1.4"},
    {'r', 2.2, "0,0 0,4;~0,2.2 0.6,3.9 2.2,4"},
    {'s', 3, "~2.8,3.3 2.3,4 0.1,4.1 0.2,2.2 2.9,1.9 3,0 0.6,-0.1 0,0.7"},
    {'t', 2.3, "~0.8,5.3 0.8,1 0.9,0 2.3,0;0,4 2.1,4"},
    {'u', 3.3, "~0,4 0,1.6 0.1,-0.1 2.5,0 3.3,1.6;3.3,4 3.3,0"},
    {'v', 3.3, "0,4 1.65,0 3.3,4"},
    {'w', 4.9, "0,4 1.2,0 2.45,3.3 3.7,0 4.9,4"},
    {'x', 3.1, "0,4 3.1,0;3.1,4 0,0"},
    {'y', 3.3, "0,4 1.65,0;3.3,4 1.2,-1.4 0.2,-2"},
    {'z', 3, "0.1,4 3,4 0,0 3,0"},
    {'{', 1.8, "~1.8,6.8 0.8,6.6 0.9,3.4 0,2.9 0.9,2.4 0.8,-0.8 1.8,-1"},
    {'|', 0.6, "0.3,6.8 0.3,-1"},
    {'}', 1.8, "~0,6.8 1,6.6 0.9,3.4 1.8,2.9 0.9,2.4 1,-0.8 0,-1"},
    {'~', 3.4, "~0,2.3 0.9,3.7 2.4,1.7 3.4,3.1"},
    {0xA7, 3, "~2.8,5.3 2.2,6 0.2,6 0.3,4.4 2.9,3.2 2.6,1.8;~0.2,0.1 0.8,-0.8 2.9,-0.7 2.7,0.8 0.1,2 0.4,3.4"},
    {0xA9, 5.4, "~2.7,6.2 0,6.2 0,-0.2 5.4,-0.2 5.4,6.2 2.7,6.2;~3.8,3.9 3.4,4.4 1.6,4.5 1.6,1.5 3.4,1.6 3.8,2.1"},
    {0xB0, 1.8, "~0.9,6 0,6 0,4.2 1.8,4.2 1.8,6 0.9,6"},
    {0xB2, 2, "~0,5.6 0.3,6.2 2,6.1 1.6,4.8 0,3.6;0,3.6 2,3.6"},
    {0xB4, 1.2, "0.1,4.8 1.1,6"},
    {0xB5, 3.3, "0,-1.6 0,4;~0,1.6 0.1,-0.1 2.5,0 3.3,1.6;3.3,4 3.3,0"},
    {0xC6, 6, "0,0 2.4,6 6,6;3,6 3,0 6,0;0.9,2.2 3,2.2;3,3.2 5.4,3.2"},
    {0xD8, 4.8, "~2.4,6 0,6 0,0 4.8,0 4.8,6 2.4,6;0.2,-0.4 4.6,6.4"},
    {0xDF, 3.6, "~0,0 0,5 0.4,6.2 3,6.2 3,3.8 1.6,3.4;~1.6,3.4 3.6,3.2 3.6,-0.1 1.2,0"},
};

// Letters that are another letter with a mark above or below it.
struct Marked {
    char32_t letter;
    char base;
    char mark;
};
const Marked markedLetters[] = {
    {0xC0, 'A', '`'}, {0xC1, 'A', '\''}, {0xC2, 'A', '^'}, {0xC3, 'A', '~'}, {0xC4, 'A', ':'}, {0xC5, 'A', 'o'},
    {0xC7, 'C', ','}, {0xC8, 'E', '`'}, {0xC9, 'E', '\''}, {0xCA, 'E', '^'}, {0xCB, 'E', ':'}, {0xCD, 'I', '\''},
    {0xD1, 'N', '~'}, {0xD3, 'O', '\''}, {0xD4, 'O', '^'}, {0xD6, 'O', ':'}, {0xD9, 'U', '`'}, {0xDA, 'U', '\''},
    {0xDC, 'U', ':'}, {0xE0, 'a', '`'}, {0xE1, 'a', '\''}, {0xE2, 'a', '^'}, {0xE3, 'a', '~'}, {0xE4, 'a', ':'},
    {0xE5, 'a', 'o'}, {0xE7, 'c', ','}, {0xE8, 'e', '`'}, {0xE9, 'e', '\''}, {0xEA, 'e', '^'}, {0xEB, 'e', ':'},
    {0xF1, 'n', '~'}, {0xF3, 'o', '\''}, {0xF4, 'o', '^'}, {0xF6, 'o', ':'}, {0xF9, 'u', '`'}, {0xFA, 'u', '\''},
    {0xFC, 'u', ':'},
};

struct Point {
    double x, y;
};
using Line = std::vector<Point>;

struct Glyph {
    double width = 0;
    std::vector<Line> lines;
};

// Cuts the corners off, three times; the ends stay where they are.
Line roundedOff(Line line) {
    for (int turn = 0; turn < 3 && line.size() > 2; ++turn) {
        Line cut{line.front()};
        for (std::size_t i = 0; i + 1 < line.size(); ++i) {
            const Point a = line[i], b = line[i + 1];
            if (i > 0) cut.push_back({a.x * 0.75 + b.x * 0.25, a.y * 0.75 + b.y * 0.25});
            if (i + 2 < line.size()) cut.push_back({a.x * 0.25 + b.x * 0.75, a.y * 0.25 + b.y * 0.75});
        }
        cut.push_back(line.back());
        line = cut;
    }
    return line;
}

std::vector<Line> readStrokes(std::string_view text) {
    std::vector<Line> lines;
    const auto number = [&] {  // and the character behind it
        double value = 0;
        const char* const end = std::from_chars(text.data(), text.data() + text.size(), value).ptr;
        text.remove_prefix(std::min(static_cast<std::size_t>(end - text.data()) + 1, text.size()));
        return value;
    };
    while (!text.empty()) {
        std::string_view rest = text.substr(0, text.find(';'));
        const std::string_view after = text.substr(std::min(rest.size() + 1, text.size()));
        const bool round = rest[0] == '~';
        text = rest.substr(round);
        Line line;
        while (!text.empty()) {
            const double x = number();
            line.push_back({x, number()});
        }
        lines.push_back(round ? roundedOff(line) : line);
        text = after;
    }
    return lines;
}

std::map<char32_t, Glyph> makeGlyphs() {
    std::map<char32_t, Glyph> glyphs;
    for (const Drawing& drawing : drawings) {
        glyphs[drawing.letter] = {drawing.width, readStrokes(drawing.strokes)};
    }
    for (const Marked& marked : markedLetters) {
        Glyph glyph = glyphs.at(static_cast<char32_t>(marked.base));
        const double middle = glyph.width / 2;
        const double top = marked.base >= 'a' ? 5.2 : 7;
        const auto add = [&](const Line& line) { glyph.lines.push_back(line); };
        switch (marked.mark) {
            case ':': add({{middle - 0.9, top}, {middle - 0.9, top}}); add({{middle + 0.9, top}, {middle + 0.9, top}}); break;
            case '\'': add({{middle - 0.3, top - 0.1}, {middle + 0.6, top + 0.9}}); break;
            case '`': add({{middle + 0.3, top - 0.1}, {middle - 0.6, top + 0.9}}); break;
            case '^': add({{middle - 0.9, top - 0.1}, {middle, top + 0.8}, {middle + 0.9, top - 0.1}}); break;
            case '~': add(roundedOff({{middle - 1.2, top}, {middle - 0.4, top + 0.8}, {middle + 0.4, top - 0.2}, {middle + 1.2, top + 0.6}})); break;
            case 'o': add(roundedOff({{middle, top + 1}, {middle - 0.7, top + 1}, {middle - 0.7, top - 0.3}, {middle + 0.7, top - 0.3}, {middle + 0.7, top + 1}, {middle, top + 1}})); break;
            default: add({{middle, 0}, {middle + 0.3, -0.8}, {middle - 0.4, -1.4}}); break;
        }
        glyphs[marked.letter] = glyph;
    }
    // The copyright sign: a C in a ring.
    glyphs[0xA9] = {6, readStrokes("~1.5,0 4.5,0 6,1.5 6,4.5 4.5,6 1.5,6 0,4.5 0,1.5 1.5,0;~4.2,1.9 3.4,1.5 2.4,1.5 1.8,2.3 1.8,3.7 2.4,4.5 3.4,4.5 4.2,4.1")};
    return glyphs;
}

const std::map<char32_t, Glyph>& glyphs() {
    static const std::map<char32_t, Glyph> all = makeGlyphs();
    return all;
}

// Shown for characters without a drawing.
const Glyph& missingGlyph() {
    static const Glyph glyph{3.6, {{{0, 0}, {0, 6}, {3.6, 6}, {3.6, 0}, {0, 0}}}};
    return glyph;
}

// Takes the next character off a UTF-8 text. Broken sequences give U+FFFD and use up one byte.
char32_t nextLetter(std::string_view& text) {
    const auto byte = [&](std::size_t i) { return static_cast<std::uint8_t>(text[i]); };
    const std::uint8_t first = byte(0);
    std::size_t length = 1;
    char32_t letter = first;
    if (first >= 0x80) {
        length = first >= 0xF0 && first < 0xF8 ? 4 : first >= 0xE0 && first < 0xF0 ? 3 : first >= 0xC2 && first < 0xE0 ? 2 : 0;
        if (length == 0 || length > text.size()) {
            text.remove_prefix(1);
            return 0xFFFD;
        }
        letter = first & (0xFFu >> (length + 1));
        for (std::size_t i = 1; i < length; ++i) {
            if ((byte(i) & 0xC0) != 0x80) {
                text.remove_prefix(1);
                return 0xFFFD;
            }
            letter = letter << 6 | (byte(i) & 0x3Fu);
        }
    }
    text.remove_prefix(length);
    return letter;
}

const Glyph& glyphOf(char32_t letter) {
    const auto found = glyphs().find(letter);
    return found == glyphs().end() ? missingGlyph() : found->second;
}

}  // namespace

void Overlay::stroke(double ax, double ay, double bx, double by, double radius, Colour colour) {
    marks_.push_back({Mark::Kind::stroke, ax, ay, bx, by, radius, colour});
}

void Overlay::seamedStrokes(const std::vector<Mark>& strokes, double seam) {
    for (Mark mark : strokes) {
        mark.radius += seam;
        mark.colour = {0.02f, 0.03f, 0.06f, mark.colour.a * 0.85f};
        marks_.push_back(mark);
    }
    marks_.insert(marks_.end(), strokes.begin(), strokes.end());
}

void Overlay::box(const Box& box, double corner, Colour colour) {
    marks_.push_back({Mark::Kind::box, box.x, box.y, box.x + box.width, box.y + box.height,
                      std::min({corner, box.width / 2, box.height / 2}), colour});
}

void Overlay::text(double x, double y, double size, std::string_view text, Colour colour, Align align) {
    const double unit = size / capital;
    if (align != Align::left) {
        x -= textWidth(text, size) * (align == Align::centre ? 0.5 : 1.0);
    }
    std::vector<Mark> strokes;
    while (!text.empty()) {
        const Glyph& glyph = glyphOf(nextLetter(text));
        for (const Line& line : glyph.lines) {
            for (std::size_t i = 0; i + 1 < line.size(); ++i) {
                strokes.push_back({Mark::Kind::stroke, x + line[i].x * unit, y - line[i].y * unit,
                                   x + line[i + 1].x * unit, y - line[i + 1].y * unit, size * 0.062, colour});
            }
        }
        x += (glyph.width + letterGap) * unit;
    }
    seamedStrokes(strokes, size * 0.075);
}

double textWidth(std::string_view text, double size) {
    double width = 0;
    while (!text.empty()) {
        width += glyphOf(nextLetter(text)).width + letterGap;
    }
    return std::max(width - letterGap, 0.0) * size / capital;
}

bool canShow(std::string_view text) {
    while (!text.empty()) {
        if (glyphs().count(nextLetter(text)) == 0) return false;
    }
    return true;
}

std::vector<std::string> wrapText(std::string_view text, double size, double width) {
    std::vector<std::string> lines;
    std::string line;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(' '), text.size());
        std::string word(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
        while (textWidth(word, size) > width) {  // a word that is too long for any line is cut
            if (!line.empty()) lines.push_back(std::exchange(line, {}));
            std::string_view rest = word;
            std::size_t fits = 0;
            do {
                fits = word.size() - rest.size();
                nextLetter(rest);
            } while (textWidth(std::string_view(word).substr(0, word.size() - rest.size()), size) <= width);
            if (fits == 0) break;  // not even one letter
            lines.push_back(word.substr(0, fits));
            word.erase(0, fits);
        }
        const std::string longer = line.empty() ? word : line + " " + word;
        if (!line.empty() && textWidth(longer, size) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = longer;
        }
    }
    if (!line.empty()) {
        lines.push_back(line);
    }
    return lines;
}

}  // namespace marble
