#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace nodewise::editor {

struct Color {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
};

struct Spot {  // a place on the canvas, in pixels
    double x = 0;
    double y = 0;
};

// A picture in memory with smooth lines and its own lettering, which consists of lines too.
class Canvas {
public:
    Canvas(int width, int height);

    int width() const { return width_; }
    int height() const { return height_; }
    std::uint32_t* pixels() { return pixels_.data(); }  // 0x00RRGGBB, row by row from the top
    Color at(int x, int y) const;

    void fill(Color color);
    void rectangle(Spot corner, double width, double height, Color color);
    void line(Spot from, Spot to, double thickness, Color color);
    void path(const std::vector<Spot>& spots, double thickness, Color color);
    void ring(Spot center, double radius, double thickness, Color color);
    void disc(Spot center, double radius, Color color);

    // `size` is the height of a capital letter. `corner` is its upper left corner. Characters without a shape of their
    // own appear as a box.
    void text(Spot corner, double size, std::string_view text, Color color);
    static double text_width(double size, std::string_view text);

    std::string bitmap_file() const;  // the content of a .bmp file

private:
    template <class Distance>
    void paint(double left, double top, double right, double bottom, Color color, Distance distance);

    int width_;
    int height_;
    std::vector<std::uint32_t> pixels_;
};

}  // namespace nodewise::editor
