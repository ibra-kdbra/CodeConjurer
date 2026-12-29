// How a unit is drawn.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "muster/world.hpp"

struct SDL_Renderer;

namespace muster {

// Draws simple shapes in pixels of the picture. Colours are 0xRRGGBB, `strength` goes from 0 (invisible) to 1.
class Brush {
public:
    Brush(SDL_Renderer* renderer, double unitOfText) : renderer_(renderer), unitOfText_(unitOfText) {}

    void fill(const Rect& area, std::uint32_t colour, double strength = 1);
    void frame(const Rect& area, double thickness, std::uint32_t colour);  // inside the area
    void line(Point a, Point b, std::uint32_t colour, double strength = 1);
    void disc(Point centre, double radius, std::uint32_t colour);
    void convex(const std::vector<Point>& corners, std::uint32_t colour);
    // The upper left corner of the first letter. Small letters look like capital ones.
    void text(Point place, const std::string& text, std::uint32_t colour);
    double textWidth(const std::string& text) const;
    double lineHeight() const;

private:
    void use(std::uint32_t colour, double strength);

    SDL_Renderer* renderer_;
    double unitOfText_;
};

// `centre` and `half` (half the edge) are in pixels of the picture. The frame of a selected unit and the sign for its state
// are drawn afterwards.
using Look = std::function<void(Brush& brush, const Unit& unit, Point centre, double half)>;
// The look for each UnitSpec::kind; units of other kinds are squares in their colour.
using Looks = std::map<int, Look>;

}  // namespace muster
