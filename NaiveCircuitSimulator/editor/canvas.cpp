#include "canvas.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace nodewise::editor {

namespace {

// Every letter is a list of strokes, every stroke a list of points on a grid of 5 columns and 9 rows. Two digits are
// one point, column and row. Row 0 is the top of capital letters, row 6 their base; 7 and 8 lie below.
constexpr std::array<const char*, 95> shapes = {
    "", "2024 2626", "1012 3032", "1016 3036 0242 0444", "413010010213334445361605 2026",             // space ! " # $
    "0640 0010110100 3545463635", "4612112031320405162644", "2022", "30121436", "10323416",         // % & ' ( )
    "2125 0244 0442", "2125 0343", "2617", "0343", "2626", "0640",                                  // * + , - . /
    "103041453616050110 0541", "112026 1636", "01103041420646", "0110304142334445361605 1333",      // 0 1 2 3
    "36300444", "400002324345361605", "30100105163645443303", "00404126",                           // 4 5 6 7
    "103041423313020110 1304051636454433", "43130201103041453616", "2222 2626", "2222 2617",        // 8 9 : ;
    "410345", "0242 0444", "014305", "01103041422324 2626", "3432221324344441301001051646",         // < = > ? @
    "0602204246 0444", "06003041423303 3344453606", "4130100105163645", "06002042442606",           // A B C D
    "40000646 0333", "400006 0333", "41301001051636454323", "0006 4046 0343", "1030 2026 1636",     // E F G H I
    "4045361605", "0006 400346", "000646", "0600234046", "06004640", "103041453616050110",          // J K L M N O
    "06003041423303", "103041453616050110 2446", "06003041423303 2346", "413010010213334445361605", // P Q R S
    "0040 2026", "000516364540", "002640", "0016233640", "0046 4006", "002340 2326", "00400646",    // T U V W X Y Z
    "30101636", "0046", "10303616", "022042", "0747", "1021",                                       // [ \ ] ^ _ `
    "12324346 441405163645", "0006 0312324345361605", "4332120305163645", "4046 4332120305163645",  // a b c d
    "04444332120305163645", "40302126 1232", "4247381807 4332120305163645", "0006 0312324346",      // e f g h
    "2226 2020", "32372818 3030", "0006 420446", "202536", "0602 03122226 23324346",                // i j k l m
    "0602 0312324346", "123243453616050312", "0208 0312324345361605", "4248 4332120305163645",      // n o p q
    "0206 03123243", "43321203143445361605", "20253646 1232", "0205163645 4246", "022642",          // r s t u v
    "0216243642", "0246 4206", "0226 4208", "02420646",                                             // w x y z
    "30202213242636", "2027", "10202233242616", "0312233443"};                                      // { | } ~
constexpr const char* micro_shape = "0208 05163645 4246";
constexpr const char* omega_shape = "061615030110304143353646";
constexpr const char* unknown_shape = "0040460600";
constexpr double units_per_letter = 6;  // advance to the next one; capitals are 6 units high as well

// Takes one character from the front of the text.
const char* next_shape(std::string_view& text) {
    const auto byte = static_cast<unsigned char>(text[0]);
    if (byte < 0x80) {
        text.remove_prefix(1);
        return byte >= 32 && byte < 127 ? shapes[byte - 32U] : unknown_shape;
    }
    std::size_t length = 1;
    while (length < text.size() && (static_cast<unsigned char>(text[length]) & 0xc0) == 0x80) ++length;
    const std::string_view character = text.substr(0, length);
    text.remove_prefix(length);
    if (character == "\xc2\xb5" || character == "\xce\xbc") return micro_shape;
    if (character == "\xce\xa9" || character == "\xe2\x84\xa6") return omega_shape;
    return unknown_shape;
}

double distance_to_line(double x, double y, Spot from, Spot to) {
    const double dx = to.x - from.x;
    const double dy = to.y - from.y;
    const double square = dx * dx + dy * dy;
    const double along = square > 0 ? std::clamp(((x - from.x) * dx + (y - from.y) * dy) / square, 0.0, 1.0) : 0.0;
    return std::hypot(x - from.x - along * dx, y - from.y - along * dy);
}

}  // namespace

Canvas::Canvas(int width, int height)
    : width_(std::max(width, 1)),
      height_(std::max(height, 1)),
      pixels_(static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_)) {}

Color Canvas::at(int x, int y) const {
    const std::uint32_t pixel = pixels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)];
    return {static_cast<std::uint8_t>(pixel >> 16), static_cast<std::uint8_t>(pixel >> 8), static_cast<std::uint8_t>(pixel)};
}

void Canvas::fill(Color color) {
    std::fill(pixels_.begin(), pixels_.end(),
              static_cast<std::uint32_t>(color.red) << 16 | static_cast<std::uint32_t>(color.green) << 8 | color.blue);
}

// Colors every pixel of a region by how deep it lies inside of a shape. `distance` is negative inside.
template <class Distance>
void Canvas::paint(double left, double top, double right, double bottom, Color color, Distance distance) {
    // Compared as floating point numbers first: places far outside do not fit into an int.
    if (!(right >= 0 && bottom >= 0 && left <= width_ && top <= height_)) return;
    const int first_x = static_cast<int>(std::max(left - 1, 0.0));
    const int first_y = static_cast<int>(std::max(top - 1, 0.0));
    const int last_x = static_cast<int>(std::min(right + 1, width_ - 1.0));
    const int last_y = static_cast<int>(std::min(bottom + 1, height_ - 1.0));
    for (int y = first_y; y <= last_y; ++y) {
        for (int x = first_x; x <= last_x; ++x) {
            const double cover = std::clamp(0.5 - distance(x + 0.5, y + 0.5), 0.0, 1.0);
            if (cover == 0) continue;
            std::uint32_t& pixel = pixels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)];
            const auto mix = [&](int shift, std::uint8_t wanted) {
                const double old = static_cast<double>((pixel >> shift) & 0xffU);
                return static_cast<std::uint32_t>(std::lround(old + cover * (wanted - old))) << shift;
            };
            pixel = mix(16, color.red) | mix(8, color.green) | mix(0, color.blue);
        }
    }
}

void Canvas::rectangle(Spot corner, double width, double height, Color color) {
    const Spot middle{corner.x + width / 2, corner.y + height / 2};
    paint(corner.x, corner.y, corner.x + width, corner.y + height, color, [&](double x, double y) {
        return std::max(std::fabs(x - middle.x) - width / 2, std::fabs(y - middle.y) - height / 2);
    });
}

void Canvas::line(Spot from, Spot to, double thickness, Color color) {
    const double half = thickness / 2;
    paint(std::min(from.x, to.x) - half, std::min(from.y, to.y) - half, std::max(from.x, to.x) + half,
          std::max(from.y, to.y) + half, color, [&](double x, double y) { return distance_to_line(x, y, from, to) - half; });
}

void Canvas::path(const std::vector<Spot>& spots, double thickness, Color color) {
    for (std::size_t i = 1; i < spots.size(); ++i) line(spots[i - 1], spots[i], thickness, color);
}

void Canvas::ring(Spot center, double radius, double thickness, Color color) {
    const double outer = radius + thickness / 2;
    paint(center.x - outer, center.y - outer, center.x + outer, center.y + outer, color, [&](double x, double y) {
        return std::fabs(std::hypot(x - center.x, y - center.y) - radius) - thickness / 2;
    });
}

void Canvas::disc(Spot center, double radius, Color color) { ring(center, 0, 2 * radius, color); }

void Canvas::text(Spot corner, double size, std::string_view text, Color color) {
    const double unit = size / 6;
    const double thickness = std::max(1.2, size / 8);
    for (; !text.empty() && corner.x < width_; corner.x += units_per_letter * unit) {
        const std::string_view shape = next_shape(text);
        const auto spot = [&](std::size_t at) {
            return Spot{corner.x + (shape[at] - '0' + 0.5) * unit, corner.y + (shape[at + 1] - '0') * unit};
        };
        for (std::size_t at = 0; at + 4 <= shape.size();) {
            line(spot(at), spot(at + 2), thickness, color);
            at += 2;
            if (at + 2 == shape.size()) break;
            if (shape[at + 2] == ' ') at += 3;
        }
    }
}

double Canvas::text_width(double size, std::string_view text) {
    double letters = 0;
    for (; !text.empty(); ++letters) next_shape(text);
    return letters * units_per_letter * size / 6;
}

std::string Canvas::bitmap_file() const {
    // Rows from the bottom to the top, each filled up to a multiple of 4 bytes.
    const std::size_t row = (static_cast<std::size_t>(width_) * 3 + 3) / 4 * 4;
    const std::size_t size = row * static_cast<std::size_t>(height_);
    std::string file = "BM";
    const auto number = [&](std::size_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) file += static_cast<char>(value >> (8 * i) & 0xff);
    };
    number(54 + size, 4);
    number(0, 4);
    number(54, 4);
    number(40, 4);  // size of the second header
    number(static_cast<std::size_t>(width_), 4);
    number(static_cast<std::size_t>(height_), 4);
    number(1, 2);
    number(24, 2);  // bits per pixel
    number(0, 4);
    number(size, 4);
    number(2835, 4);  // 72 pixels per inch, given per meter
    number(2835, 4);
    number(0, 8);
    for (int y = height_ - 1; y >= 0; --y) {
        const std::size_t begin = file.size();
        for (int x = 0; x < width_; ++x) {
            const Color color = at(x, y);
            file += static_cast<char>(color.blue);
            file += static_cast<char>(color.green);
            file += static_cast<char>(color.red);
        }
        file.resize(begin + row, '\0');
    }
    return file;
}

}  // namespace nodewise::editor
