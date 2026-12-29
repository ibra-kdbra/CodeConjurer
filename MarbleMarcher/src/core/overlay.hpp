// Text and simple shapes over the picture, as a list of strokes and boxes in picture points. The window draws it, the
// tests look at it.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace marble {

struct Colour {
    float r = 1, g = 1, b = 1, a = 1;
};

struct Box {
    double x = 0, y = 0, width = 0, height = 0;  // y grows downwards

    bool holds(double px, double py) const { return px >= x && py >= y && px < x + width && py < y + height; }
    bool inside(double w, double h) const { return x >= 0 && y >= 0 && x + width <= w && y + height <= h; }
    bool overlaps(const Box& o) const {
        return x < o.x + o.width && o.x < x + width && y < o.y + o.height && o.y < y + height;
    }
};

// A stroke with round ends from (ax, ay) to (bx, by), or a box with round corners between these corners.
struct Mark {
    enum class Kind { stroke, box };
    Kind kind = Kind::stroke;
    double ax = 0, ay = 0, bx = 0, by = 0;
    double radius = 1;  // half the width of the stroke, or the radius of the corners
    Colour colour;
};

class Overlay {
public:
    void clear() { marks_.clear(); }
    const std::vector<Mark>& marks() const { return marks_; }

    void stroke(double ax, double ay, double bx, double by, double radius, Colour colour);
    // With a dark seam, so that it can be seen on every background.
    void seamedStrokes(const std::vector<Mark>& strokes, double seam);
    void box(const Box& box, double corner, Colour colour);

    enum class Align { left, centre, right };
    // `y` is the base line, `size` the height of a capital letter.
    void text(double x, double y, double size, std::string_view text, Colour colour, Align align = Align::left);

private:
    std::vector<Mark> marks_;
};

// Width of a text with capital letters of the height `size`.
double textWidth(std::string_view text, double size);
// Is there a drawing for every character?
bool canShow(std::string_view text);
// Breaks a text at blanks into lines that are not wider than `width`.
std::vector<std::string> wrapText(std::string_view text, double size, double width);

}  // namespace marble
