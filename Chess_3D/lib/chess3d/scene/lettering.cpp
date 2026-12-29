#include "chess3d/scene/lettering.hpp"

#include <algorithm>
#include <unordered_map>
#include <cmath>
#include <cstdlib>
#include <locale>
#include <sstream>
#include <tuple>

#include "chess3d/scene/vec.hpp"

namespace scene {

namespace {

/// The drawing of one character: its width, then strokes. "m x y" lifts the pen and moves it, "l x y" draws a line, and
/// "a cx cy rx ry from to" draws part of an ellipse, angles in degrees, counter-clockwise when they grow. An arc begins with a lifted pen.
struct Drawing {
    char32_t character;
    float width;
    const char* strokes;
};

constexpr Drawing drawings[] = {
    {U' ', 2.2F, ""},
    {U'!', 1.0F, "m .5 7 l .5 2.2 m .5 .1 l .5 .2"},
    {U'"', 2.0F, "m .4 7 l .4 5.2 m 1.6 7 l 1.6 5.2"},
    {U'#', 4.8F, "m 1.4 .6 l 2 6.4 m 3 .6 l 3.6 6.4 m .3 2.5 l 4.5 2.5 m .5 4.5 l 4.7 4.5"},
    {U'$', 4.4F, "a 2.2 4.8 1.9 1.3 35 270 a 2.2 2.2 2.1 1.3 90 -145 m 2.2 7.2 l 2.2 -.2"},
    {U'%', 6.0F, "a 1.3 5.6 1.2 1.4 0 360 a 4.7 1.4 1.2 1.4 0 360 m 4.8 7 l 1.2 0"},
    {U'&', 5.4F, "m 5.4 0 l 1.3 4.8 a 2.4 5.5 1.3 1.5 212 -40 l .9 3 a 2 1.8 1.8 1.8 130 335 l 5 3"},
    {U'\'', 1.0F, "m .5 7 l .5 5.2"},
    {U'(', 1.8F, "a 3.6 3.1 3.5 5.6 130 230"},
    {U')', 1.8F, "a -1.8 3.1 3.5 5.6 50 -50"},
    {U'*', 3.4F, "m 1.7 6.8 l 1.7 3.6 m .3 6 l 3.1 4.4 m 3.1 6 l .3 4.4"},
    {U'+', 4.0F, "m 2 .9 l 2 4.9 m 0 2.9 l 4 2.9"},
    {U',', 1.0F, "m .6 .2 l .1 -1.3"},
    {U'-', 2.6F, "m 0 2.9 l 2.6 2.9"},
    {U'.', 1.0F, "m .5 .1 l .5 .2"},
    {U'/', 3.2F, "m 0 -.8 l 3.2 7.6"},
    {U'0', 4.4F, "a 2.2 3.5 2.2 3.5 0 360"},
    {U'1', 4.4F, "m .9 5.6 l 2.7 7 l 2.7 0"},
    {U'2', 4.4F, "a 2.2 5 2 2 165 -35 l .1 0 l 4.3 0"},
    {U'3', 4.4F, "a 2.1 5.3 1.9 1.7 150 -90 a 2.1 1.8 2.2 1.8 90 -150"},
    {U'4', 4.4F, "m 3.3 0 l 3.3 7 l 0 2 l 4.4 2"},
    {U'5', 4.4F, "m 4 7 l .8 7 l .42 3.7 a 2.1 2.25 2.2 2.25 140 -145"},
    {U'6', 4.4F, "a 2.2 2.2 2.2 2.2 0 360 a 3.6 2.4 3.6 4.6 180 108"},
    {U'7', 4.4F, "m 0 7 l 4.4 7 l 1.4 0"},
    {U'8', 4.4F, "a 2.2 5.3 1.8 1.7 0 360 a 2.2 1.8 2.2 1.8 0 360"},
    {U'9', 4.4F, "a 2.2 4.8 2.2 2.2 0 360 a .8 4.6 3.6 4.6 0 -72"},
    {U':', 1.0F, "m .5 .1 l .5 .2 m .5 4 l .5 4.1"},
    {U';', 1.0F, "m .6 .2 l .1 -1.3 m .5 4 l .5 4.1"},
    {U'<', 3.8F, "m 3.8 5.2 l 0 2.9 l 3.8 .6"},
    {U'=', 4.0F, "m 0 3.9 l 4 3.9 m 0 1.9 l 4 1.9"},
    {U'>', 3.8F, "m 0 5.2 l 3.8 2.9 l 0 .6"},
    {U'?', 3.8F, "a 1.9 5.2 1.8 1.8 170 -50 l 1.9 2.9 l 1.9 2.1 m 1.9 .1 l 1.9 .2"},
    {U'@', 6.6F, "a 3.2 3 1.4 1.7 0 360 m 4.6 4.7 l 4.6 2.2 a 5.6 2.4 1 1.2 180 360 a 3.3 3 3.3 3.8 -8 300"},
    {U'A', 5.0F, "m 0 0 l 2.5 7 l 5 0 m .9 2.4 l 4.1 2.4"},
    {U'B', 4.6F, "m 2.6 3.6 l 0 3.6 m 2.7 0 l 0 0 l 0 7 l 2.6 7 a 2.6 5.3 1.7 1.7 90 -90 a 2.7 1.8 1.8 1.8 90 -90"},
    {U'C', 4.8F, "a 2.9 3.5 2.9 3.5 50 310"},
    {U'D', 5.0F, "m 1.8 0 l 0 0 l 0 7 l 1.8 7 a 1.8 3.5 3.2 3.5 90 -90"},
    {U'E', 4.0F, "m 4 7 l 0 7 l 0 0 l 4 0 m 0 3.6 l 3.4 3.6"},
    {U'F', 4.0F, "m 4 7 l 0 7 l 0 0 m 0 3.6 l 3.3 3.6"},
    {U'G', 5.2F, "a 2.9 3.5 2.9 3.5 50 312 l 5.1 3.2 l 3.1 3.2"},
    {U'H', 5.0F, "m 0 0 l 0 7 m 5 0 l 5 7 m 0 3.6 l 5 3.6"},
    {U'I', 1.0F, "m .5 0 l .5 7"},
    {U'J', 3.6F, "m 3.6 7 l 3.6 2 a 1.8 2 1.8 2 0 -170"},
    {U'K', 4.8F, "m 0 0 l 0 7 m 4.6 7 l 0 2.7 m 1.6 4.2 l 4.8 0"},
    {U'L', 3.8F, "m 0 7 l 0 0 l 3.8 0"},
    {U'M', 6.0F, "m 0 0 l 0 7 l 3 2.2 l 6 7 l 6 0"},
    {U'N', 5.0F, "m 0 0 l 0 7 l 5 0 l 5 7"},
    {U'O', 5.8F, "a 2.9 3.5 2.9 3.5 0 360"},
    {U'P', 4.6F, "m 0 0 l 0 7 l 2.6 7 a 2.6 5.1 2 1.9 90 -90 l 0 3.2"},
    {U'Q', 5.8F, "a 2.9 3.5 2.9 3.5 0 360 m 3.6 1.8 l 5.8 -.5"},
    {U'R', 4.8F, "m 0 0 l 0 7 l 2.6 7 a 2.6 5.1 2 1.9 90 -90 l 0 3.2 m 2.4 3.2 l 4.8 0"},
    {U'S', 4.6F, "a 2.3 5.25 2.1 1.75 35 270 a 2.3 1.75 2.3 1.75 90 -145"},
    {U'T', 5.0F, "m 0 7 l 5 7 m 2.5 7 l 2.5 0"},
    {U'U', 5.0F, "m 0 7 l 0 2.5 a 2.5 2.5 2.5 2.5 180 360 l 5 7"},
    {U'V', 5.0F, "m 0 7 l 2.5 0 l 5 7"},
    {U'W', 7.4F, "m 0 7 l 1.9 0 l 3.7 6 l 5.5 0 l 7.4 7"},
    {U'X', 4.8F, "m 0 0 l 4.8 7 m 0 7 l 4.8 0"},
    {U'Y', 5.0F, "m 0 7 l 2.5 3.4 l 5 7 m 2.5 3.4 l 2.5 0"},
    {U'Z', 4.6F, "m 0 7 l 4.6 7 l 0 0 l 4.6 0"},
    {U'[', 1.6F, "m 1.6 8 l 0 8 l 0 -1.4 l 1.6 -1.4"},
    {U'\\', 3.2F, "m 0 7.6 l 3.2 -.8"},
    {U']', 1.6F, "m 0 8 l 1.6 8 l 1.6 -1.4 l 0 -1.4"},
    {U'\u21e7', 4.4F, "m 1.3 0 l 1.3 3.2 l 0 3.2 l 2.2 6.4 l 4.4 3.2 l 3.1 3.2 l 3.1 0 l 1.3 0"},  // the sign on the shift key
    {U'^', 3.6F, "m 0 4.4 l 1.8 7 l 3.6 4.4"},
    {U'_', 4.4F, "m 0 -1 l 4.4 -1"},
    {U'`', 1.6F, "m 0 7.2 l 1.4 5.8"},
    {U'a', 4.0F, "a 2 2.5 2 2.5 0 360 m 4 5 l 4 0"},
    {U'b', 4.0F, "a 2 2.5 2 2.5 0 360 m 0 7.2 l 0 0"},
    {U'c', 3.6F, "a 2 2.5 2 2.5 48 312"},
    {U'd', 4.0F, "a 2 2.5 2 2.5 0 360 m 4 7.2 l 4 0"},
    {U'e', 4.0F, "m .05 2.7 l 4 2.7 a 2 2.5 2 2.5 5 310"},
    {U'f', 2.6F, "m .9 0 l .9 5.6 a 2.3 5.6 1.4 1.6 180 80 m 0 4.8 l 2.4 4.8"},
    {U'g', 4.0F, "a 2 2.5 2 2.5 0 360 m 4 5 l 4 -.2 a 2 -.2 2 1.9 0 -150"},
    {U'h', 4.0F, "m 0 7.2 l 0 0 a 2 3 2 2 180 0 l 4 0"},
    {U'i', 1.0F, "m .5 5 l .5 0 m .5 6.8 l .5 6.9"},
    {U'j', 1.6F, "m 1.1 5 l 1.1 -.6 a -.1 -.6 1.2 1.4 0 -80 m 1.1 6.8 l 1.1 6.9"},
    {U'k', 3.7F, "m 0 0 l 0 7.2 m 3.5 5 l 0 1.9 m 1.3 3.1 l 3.7 0"},
    {U'l', 1.0F, "m .5 7.2 l .5 0"},
    {U'm', 6.4F, "m 0 5 l 0 0 a 1.6 3.4 1.6 1.6 180 0 l 3.2 0 a 4.8 3.4 1.6 1.6 180 0 l 6.4 0"},
    {U'n', 4.0F, "m 0 5 l 0 0 a 2 3 2 2 180 0 l 4 0"},
    {U'o', 4.0F, "a 2 2.5 2 2.5 0 360"},
    {U'p', 4.0F, "a 2 2.5 2 2.5 0 360 m 0 5 l 0 -2.1"},
    {U'q', 4.0F, "a 2 2.5 2 2.5 0 360 m 4 5 l 4 -2.1"},
    {U'r', 2.6F, "m 0 5 l 0 0 a 1.9 3 1.9 2 180 70"},
    {U's', 3.6F, "a 1.8 3.75 1.6 1.25 35 270 a 1.8 1.25 1.8 1.25 90 -145"},
    {U't', 2.7F, "m .9 6.6 l .9 1.4 a 2.2 1.4 1.3 1.4 180 290 m 0 4.8 l 2.4 4.8"},
    {U'u', 4.0F, "m 0 5 l 0 2 a 2 2 2 2 180 360 m 4 5 l 4 0"},
    {U'v', 4.0F, "m 0 5 l 2 0 l 4 5"},
    {U'w', 6.0F, "m 0 5 l 1.5 0 l 3 4.4 l 4.5 0 l 6 5"},
    {U'x', 3.8F, "m 0 0 l 3.8 5 m 0 5 l 3.8 0"},
    {U'y', 4.0F, "m 0 5 l 2 0 m 4 5 l 1.2 -2.1"},
    {U'z', 3.6F, "m 0 5 l 3.6 5 l 0 0 l 3.6 0"},
    {U'{', 2.4F, "m 2.4 8 l 1.6 7.6 l 1.2 6.8 l 1.2 4.4 l 0 3.3 l 1.2 2.2 l 1.2 -.2 l 1.6 -1 l 2.4 -1.4"},
    {U'|', 1.0F, "m .5 8 l .5 -1.4"},
    {U'}', 2.4F, "m 0 8 l .8 7.6 l 1.2 6.8 l 1.2 4.4 l 2.4 3.3 l 1.2 2.2 l 1.2 -.2 l .8 -1 l 0 -1.4"},
    {U'~', 4.4F, "m 0 2.4 l .7 3.4 l 1.5 3.6 l 2.9 2.4 l 3.7 2.6 l 4.4 3.6"},
};

constexpr Drawing unknown = {0, 4.0F, "m 0 0 l 0 6 l 4 6 l 4 0 l 0 0"};

Glyph trace(const Drawing& drawing) {
    Glyph glyph;
    glyph.width = drawing.width;
    std::istringstream input{std::string(drawing.strokes)};
    input.imbue(std::locale::classic());
    double x = 0;
    double y = 0;
    const auto lineTo = [&](double nx, double ny) {
        glyph.strokes.push_back({static_cast<float>(x), static_cast<float>(y), static_cast<float>(nx), static_cast<float>(ny)});
        x = nx;
        y = ny;
    };
    char command = 0;
    while (input >> command) {
        if (command == 'a') {
            double cx = 0, cy = 0, rx = 0, ry = 0, from = 0, to = 0;
            input >> cx >> cy >> rx >> ry >> from >> to;
            const int steps = std::max(3, static_cast<int>(std::ceil(std::abs(to - from) / 24)));
            const auto at = [&](int i) {
                const double angle = (from + (to - from) * i / steps) * pi / 180;
                return std::pair{cx + rx * std::cos(angle), cy + ry * std::sin(angle)};
            };
            std::tie(x, y) = at(0);
            for (int i = 1; i <= steps; ++i) lineTo(at(i).first, at(i).second);
        } else {
            double nx = 0, ny = 0;
            input >> nx >> ny;
            if (command == 'l') {
                lineTo(nx, ny);
            } else {
                x = nx;
                y = ny;
            }
        }
    }
    return glyph;
}

/// The letter without its accent for U+00C0 to U+00FF; a blank for signs that have no simple form.
constexpr char plainLetters[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo ouuuuypy";

struct Alphabet {
    std::unordered_map<char32_t, Glyph> letters;
    Glyph box = trace(unknown);

    Alphabet() {
        for (const Drawing& drawing : drawings) letters.emplace(drawing.character, trace(drawing));
    }
};

}  // namespace

const Glyph& glyphFor(char32_t character) {
    static const Alphabet alphabet;
    if (character >= 0xc0 && character <= 0xff) {
        const char plain = plainLetters[character - 0xc0];
        if (plain != ' ') character = static_cast<unsigned char>(plain);
    }
    const auto found = alphabet.letters.find(character);
    return found == alphabet.letters.end() ? alphabet.box : found->second;
}

char32_t nextCharacter(std::string_view& text) {
    const auto first = static_cast<unsigned char>(text.front());
    text.remove_prefix(1);
    if (first < 0x80) return first;
    const int more = first >= 0xf0 && first < 0xf5 ? 3 : first >= 0xe0 && first < 0xf0 ? 2 : first >= 0xc2 && first < 0xe0 ? 1 : 0;
    if (more == 0 || text.size() < static_cast<std::size_t>(more)) return 0xfffd;
    char32_t value = first & (0x3f >> more);
    for (int i = 0; i < more; ++i) {
        const auto next = static_cast<unsigned char>(text[static_cast<std::size_t>(i)]);
        if ((next & 0xc0) != 0x80) return 0xfffd;
        value = (value << 6) | (next & 0x3f);
    }
    text.remove_prefix(static_cast<std::size_t>(more));
    return value;
}

double textWidth(std::string_view text, double size) {
    double units = 0;
    while (!text.empty()) units += glyphFor(nextCharacter(text)).width + letterGap;
    return units > 0 ? (units - letterGap) * size / unitsPerSize : 0;
}

std::string fitText(std::string_view text, double size, double width) {
    if (textWidth(text, size) <= width) return std::string(text);
    std::string best;
    std::string_view rest = text;
    while (!rest.empty()) {
        nextCharacter(rest);
        const std::string shorter = std::string(text.substr(0, text.size() - rest.size())) + "...";
        if (textWidth(shorter, size) > width) break;
        best = shorter;
    }
    return best;
}

double sizeThatFits(std::string_view text, double width, double height, double largest, double smallest) {
    for (double size = largest; size > smallest; size *= 0.97)
        if (static_cast<double>(wrapText(text, size, width).size()) * size * lineDistance <= height + 1e-6) return size;
    return smallest;
}

std::vector<std::string> wrapText(std::string_view text, double size, double width) {
    std::vector<std::string> lines;
    std::string line;
    const auto finishLine = [&] {
        lines.push_back(line);
        line.clear();
    };
    std::size_t i = 0;
    while (i < text.size()) {
        const std::size_t end = std::min(text.find(' ', i), text.size());
        std::string_view word = text.substr(i, end - i);
        i = end + 1;
        const std::string joined = line.empty() ? std::string(word) : line + ' ' + std::string(word);
        if (textWidth(joined, size) <= width) {
            line = joined;
            continue;
        }
        if (!line.empty()) finishLine();
        while (textWidth(word, size) > width) {
            std::string_view rest = word;
            std::size_t fits = 0;
            while (!rest.empty()) {
                nextCharacter(rest);
                const std::size_t length = word.size() - rest.size();
                if (textWidth(word.substr(0, length), size) > width && fits > 0) break;
                fits = length;
            }
            line = word.substr(0, fits);
            word.remove_prefix(fits);
            finishLine();
        }
        line = word;
    }
    if (!line.empty()) finishLine();
    return lines;
}

}  // namespace scene
