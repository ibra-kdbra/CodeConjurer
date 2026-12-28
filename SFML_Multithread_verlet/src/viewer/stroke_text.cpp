#include "stroke_text.hpp"

#include <cmath>

namespace verlet::viewer {
namespace {

/// The shape of a character: pairs of digits x y, joined to a line; a space lifts the pen.
const char* shape_of(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    switch (c) {
        case ' ': return "";
        case 'A': return "0602204246 0444";
        case 'B': return "06003041423303 3344453606";
        case 'C': return "4130100105163645";
        case 'D': return "00062644422000";
        case 'E': return "40000646 0333";
        case 'F': return "400006 0333";
        case 'G': return "41301001051636454323";
        case 'H': return "0006 4046 0343";
        case 'I': return "1030 2026 1636";
        case 'J': return "4045361605";
        case 'K': return "0006 4004 1346";
        case 'L': return "000646";
        case 'M': return "0600234046";
        case 'N': return "06004640";
        case 'O': return "100105163645413010";
        case 'P': return "06003041423303";
        case 'Q': return "100105163645413010 2446";
        case 'R': return "06003041423303 2346";
        case 'S': return "413010010213334445361605";
        case 'T': return "0040 2026";
        case 'U': return "000516364540";
        case 'V': return "002640";
        case 'W': return "0016233640";
        case 'X': return "0046 4006";
        case 'Y': return "002340 2326";
        case 'Z': return "00400646";
        case '0': return "100105163645413010 1432";
        case '1': return "112026 1636";
        case '2': return "01103041420646";
        case '3': return "01103041423313 334445361605";
        case '4': return "36300444";
        case '5': return "400002324345361605";
        case '6': return "4130100105163645443303";
        case '7': return "004026";
        case '8': return "103041423313020110 1304051636454433";
        case '9': return "4313020110304145361605";
        case '.': return "2526";
        case ',': return "2517";
        case ':': return "2122 2526";
        case ';': return "2122 2517";
        case '-': return "1333";
        case '+': return "0343 2125";
        case '=': return "0242 0444";
        case '/': return "0640";
        case '%': return "0640 0010110100 3545463635";
        case '(': return "30212536";
        case ')': return "10212516";
        case '[': return "30202636";
        case ']': return "10202616";
        case '<': return "410345";
        case '>': return "014305";
        case '!': return "2024 2526";
        case '?': return "01103041422324 2526";
        case '\'': return "2021";
        case '*': return "0145 4105 2026";
        case '#': return "1016 3036 0242 0444";
        case '_': return "0646";
        case '|': return "2026";
        default: return "0040460600";
    }
}

}  // namespace

std::vector<Stroke> strokes_of(std::string_view text, float x, float y, float unit) {
    std::vector<Stroke> strokes;
    float left = x;
    for (const char c : text) {
        if (c == '\n') {
            left = x;
            y += static_cast<float>(line_advance) * unit;
            continue;
        }
        const std::string_view shape = shape_of(c);
        // A line runs from every point to the next one, unless a space lies between them.
        for (std::size_t i = 0; i + 3 < shape.size(); i += shape[i + 2] == ' ' ? 3 : 2) {
            if (shape[i + 2] == ' ') continue;
            const auto at = [&](std::size_t place, float origin) {
                return origin + static_cast<float>(shape[place] - '0') * unit;
            };
            strokes.push_back({at(i, left), at(i + 1, y), at(i + 2, left), at(i + 3, y)});
        }
        left += static_cast<float>(glyph_advance) * unit;
    }
    return strokes;
}

std::array<Corner, 4> outline_of(const Stroke& s, float thickness) {
    const float length = std::hypot(s.x2 - s.x1, s.y2 - s.y1);
    const float half = 0.5f * thickness;
    // Half a thickness along the stroke; to the right for a stroke without length.
    const float dx = length > 0 ? half * (s.x2 - s.x1) / length : half;
    const float dy = length > 0 ? half * (s.y2 - s.y1) / length : 0.0f;
    return {{{s.x1 - dx - dy, s.y1 - dy + dx},
             {s.x1 - dx + dy, s.y1 - dy - dx},
             {s.x2 + dx + dy, s.y2 + dy - dx},
             {s.x2 + dx - dy, s.y2 + dy + dx}}};
}

}  // namespace verlet::viewer
