#include "drawing.h"

#include <cmath>
#include <string_view>

namespace snake {

namespace {

/// The letters are drawn with a pen over a grid of 3 x 5 points. Each pair of digits is a point, column and row from
/// the upper left; a comma lifts the pen.
std::string_view strokes(char sign)
{
    switch (sign) {
    case 'A': return "0401102124,0222";
    case 'B': return "00041423120200,00102112";
    case 'C': return "2110010314,1423";
    case 'D': return "000414232110,1000";
    case 'E': return "20000424,0212";
    case 'F': return "200004,0212";
    case 'G': return "21100103142322,2212";
    case 'H': return "0004,2024,0222";
    case 'I': return "0020,1014,0424";
    case 'J': return "2023140302";
    case 'K': return "0004,200224";
    case 'L': return "000424";
    case 'M': return "0400122024";
    case 'N': return "04002420";
    case 'O': return "10010314232110";
    case 'P': return "040010211202";
    case 'Q': return "10010314232110,1324";
    case 'R': return "040010211202,1224";
    case 'S': return "2110010212231403";
    case 'T': return "0020,1014";
    case 'U': return "0003142320";
    case 'V': return "001420";
    case 'W': return "0004122420";
    case 'X': return "0024,2004";
    case 'Y': return "001220,1214";
    case 'Z': return "00200424";
    case '0': return "0020240400,0420";
    case '1': return "011014,0424";
    case '2': return "0110210424";
    case '3': return "0020122314,1403";
    case '4': return "24200323";
    case '5': return "200002122314,1404";
    case '6': return "20100103142312,1202";
    case '7': return "00201214";
    case '8': return "10012314032110";
    case '9': return "2212011021231404";
    case '.': return "1414";
    case ',': return "1304";
    case ':': return "1111,1313";
    case ';': return "1111,1304";
    case '!': return "1012,1414";
    case '?': return "0110211213,1414";
    case '-': return "0222";
    case '+': return "0222,1113";
    case '=': return "0121,0323";
    case '_': return "0424";
    case '/': return "0420";
    case '\\': return "0024";
    case '(': return "20111324";
    case ')': return "00111304";
    case '[': return "20101424";
    case ']': return "00101404";
    case '<': return "210223";
    case '>': return "012203";
    case '\'': return "1011";
    case '"': return "0001,2021";
    case '%': return "0420,0000,2424";
    case '*': return "0123,0321,1113";
    case '#': return "0121,0323,0004,2024";
    case '&': return "2410010324,0321";
    case '@': return "12222110010314";
    case '|': return "1014";
    case ' ': return "";
    default: return "0121230301";
    }
}

/// In units of the grid. The pen reaches beyond the grid by half its thickness on every side.
constexpr float pen = 0.5F;
constexpr float letter_height = 4.0F + pen;
constexpr float letter_width = 2.0F + pen;
constexpr float advance = 3.0F;

/// The sign that is drawn for the character at `at`: letters become capital ones, accents are left out.
char drawn_sign(const std::string& text, std::size_t at)
{
    static constexpr char latin[] = "AAAAAAACEEEEIIIIDNOOOOOXOUUUUYTS"; // U+00C0 to U+00DF, and 32 further their small forms
    const auto first = static_cast<unsigned char>(text[at]);
    if (first >= 'a' && first <= 'z')
        return static_cast<char>(first - 'a' + 'A');
    if (first == 0xC3 && at + 1 < text.size())
        return latin[(static_cast<unsigned char>(text[at + 1]) - 0x80) % 32];
    return text[at];
}

bool continues_character(char byte)
{
    return (static_cast<unsigned char>(byte) & 0xC0u) == 0x80u;
}

} // namespace

std::size_t character_count(const std::string& text)
{
    std::size_t count = 0;
    for (const char byte : text)
        if (!continues_character(byte))
            ++count;
    return count;
}

void Canvas::rectangle(const Rectangle& area, Colour colour)
{
    const float right = area.x + area.width, bottom = area.y + area.height;
    shapes_.push_back({{{{area.x, area.y}, {right, area.y}, {right, bottom}, {area.x, bottom}}}, colour});
}

void Canvas::line(Point from, Point to, float thickness, Colour colour)
{
    float dx = to.x - from.x, dy = to.y - from.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    const float half = thickness / 2;
    if (length > 0) {
        dx *= half / length;
        dy *= half / length;
    } else {
        dx = half;
        dy = 0;
    }
    // Both ends reach half the thickness further, so that the parts of a letter join.
    from = {from.x - dx, from.y - dy};
    to = {to.x + dx, to.y + dy};
    shapes_.push_back({{{{from.x - dy, from.y + dx},
                         {to.x - dy, to.y + dx},
                         {to.x + dy, to.y - dx},
                         {from.x + dy, from.y - dx}}},
                       colour});
}

float Canvas::text_width(float height, const std::string& text)
{
    const std::size_t count = character_count(text);
    return count == 0 ? 0 : height / letter_height * (advance * static_cast<float>(count - 1) + letter_width);
}

void Canvas::text(float x, float y, float height, const std::string& text, Colour colour)
{
    const float unit = height / letter_height;
    x += unit * pen / 2;
    y += unit * pen / 2;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (continues_character(text[i]))
            continue;
        const std::string_view points = strokes(drawn_sign(text, i));
        const auto point = [&](std::size_t p) {
            return Point{x + unit * static_cast<float>(points[p] - '0'),
                         y + unit * static_cast<float>(points[p + 1] - '0')};
        };
        for (std::size_t p = 0; p + 3 < points.size();) {
            if (points[p + 2] == ',') {
                p += 3;
                continue;
            }
            line(point(p), point(p + 2), unit * pen, colour);
            p += 2;
        }
        x += unit * advance;
    }
}

void Canvas::centred_text(float middle, float y, float height, const std::string& text, Colour colour)
{
    this->text(middle - text_width(height, text) / 2, y, height, text, colour);
}

void Canvas::right_text(float right, float y, float height, const std::string& text, Colour colour)
{
    this->text(right - text_width(height, text), y, height, text, colour);
}

} // namespace snake
