#include "strokes.hpp"

#include <cstring>

namespace muster::strokes {
namespace {

// Pairs of digits are points (x, y), a space lifts the pen.
const char* shapeOf(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    switch (c) {
        case ' ': return "";
        case 'A': return "0602204246 0444";
        case 'B': return "06003041423303 3344453606";
        case 'C': return "4130100105163645";
        case 'D': return "00204244260600";
        case 'E': return "40000646 0333";
        case 'F': return "400006 0333";
        case 'G': return "41301001051636454323";
        case 'H': return "0006 4046 0343";
        case 'I': return "1030 2026 1636";
        case 'J': return "4045361605";
        case 'K': return "0006 400346";
        case 'L': return "000646";
        case 'M': return "0600234046";
        case 'N': return "06004640";
        case 'O': return "103041453616050110";
        case 'P': return "06003041423303";
        case 'Q': return "103041453616050110 2446";
        case 'R': return "06003041423303 2346";
        case 'S': return "413010010213334445361605";
        case 'T': return "0040 2026";
        case 'U': return "000516364540";
        case 'V': return "002640";
        case 'W': return "0016233640";
        case 'X': return "0046 4006";
        case 'Y': return "002340 2326";
        case 'Z': return "00400646";
        case '0': return "103041453616050110 1432";
        case '1': return "112026 1636";
        case '2': return "0110304142 420646";
        case '3': return "01103041423344453616 1605 2333";
        case '4': return "36300444";
        case '5': return "400003334445 453606";
        case '6': return "40200205163645443303";
        case '7': return "004016";
        case '8': return "1302011030414233130405163645 454433";
        case '9': return "06264441301001021343";
        case '.': return "2626";
        case ',': return "2517";
        case ':': return "2222 2525";
        case '-': return "1333";
        case '+': return "0343 2125";
        case '/': return "0640";
        case '(': return "30212536";
        case ')': return "10212516";
        case '\'': return "2021";
        case '!': return "2024 2626";
        case '?': return "01103041422324 2626";
        case '=': return "0242 0444";
        case '_': return "0646";
        case '%': return "0640 0101 4545";
        case '<': return "400346";
        case '>': return "004306";
        default: return nullptr;
    }
}

}  // namespace

bool isKnown(char letter) { return shapeOf(letter) != nullptr; }

void visit(char letter, const std::function<void(Point, Point)>& draw) {
    const char* shape = shapeOf(letter);
    if (!shape) shape = "0040460600";
    const std::size_t length = std::strlen(shape);
    const auto pointAt = [&](std::size_t i) { return Point{static_cast<double>(shape[i] - '0'), static_cast<double>(shape[i + 1] - '0')}; };
    for (std::size_t i = 0; i + 3 < length;) {
        if (shape[i + 2] == ' ') {
            i += 3;
            continue;
        }
        draw(pointAt(i), pointAt(i + 2));
        i += 2;
    }
}

}  // namespace muster::strokes
