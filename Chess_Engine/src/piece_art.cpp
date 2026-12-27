#include "piece_art.hpp"

#include <algorithm>
#include <array>
#include <vector>

/*
  Each piece is a list of shapes, drawn one over the other from the foot to the head. The square
  goes from 0 to 100 in both directions.
*/

namespace Chess
{

namespace {

// A flat ring around the axis of the piece, with round ends
Outline ring(double half_width, double top, double bottom) {
   const double r = (bottom - top) / 2;
   return Path(50, top).arc(50 - half_width + r, top + r, r, r, -90, -270).line(50, bottom).mirrored(50);
}

struct Part {
   // Marks are the details over the body
   enum Kind { Body, Mark } kind;
   Shape shape;
};

Part body(const Outline& outline) { return { Part::Body, Shape::filled(outline) }; }
Part mark(const Outline& outline) { return { Part::Mark, Shape::filled(outline) }; }

using Drawing = std::vector<Part>;

Drawing pawn() {
   return {
      body(Path(50, 54).line(43.5, 56).curve(43.5, 67, 38.5, 73, 34, 81).line(50, 81).mirrored(50)),
      body(ring(23, 79.5, 90)),
      body(ellipse(50, 43, 12.5, 12.5)),
      body(ring(15, 54, 61.5)),
   };
}

Drawing rook() {
   return {
      body(Path(50, 38).line(35, 38).curve(37, 54, 36, 64, 31, 78).line(50, 78).mirrored(50)),
      body(ring(27, 79, 90)),
      body(ring(21, 72, 80.5)),
      body(Path(50, 20).line(44, 20).line(44, 27).line(37, 27).line(37, 20).line(26, 20)
         .line(26, 35).curve(26, 39, 30, 42, 34, 43).line(50, 43).mirrored(50)),
      mark(Path(50, 50).curve(47.5, 50, 46.5, 52, 46.5, 54).line(46.5, 64).line(50, 64).mirrored(50)),
   };
}

Drawing bishop() {
   return {
      body(Path(50, 54).line(41, 56).curve(42, 66, 38, 72, 33, 78).line(50, 78).mirrored(50)),
      body(ring(25, 79, 90)),
      body(ring(18, 72, 80.5)),
      body(ellipse(50, 15, 5.5, 5.5)),
      body(Path(50, 18).curve(42, 25, 31.5, 34, 31.5, 44).curve(31.5, 50, 36, 55, 42, 57).line(50, 57).mirrored(50)),
      body(ring(15, 55, 62)),
      { Part::Mark, Shape::line(Path(58, 32).line(50.5, 43).points(), 4) },
   };
}

Drawing queen() {
   return {
      body(Path(50, 52).line(40, 54).curve(42, 64, 38, 71, 32, 78).line(50, 78).mirrored(50)),
      body(ring(28, 79, 90)),
      body(ring(21, 72, 80.5)),
      body(Path(50, 15).line(48, 15).curve(47, 30, 45, 38, 41, 38).curve(37, 38, 35, 32, 34, 20).line(30, 20)
         .curve(31, 34, 31, 41, 27, 41).curve(23, 41, 20, 36, 17, 28).line(13, 30).curve(19, 42, 28, 48, 32, 57)
         .line(50, 57).mirrored(50)),
      body(ellipse(15, 29, 5, 5)),
      body(ellipse(85, 29, 5, 5)),
      body(ellipse(32, 20, 5, 5)),
      body(ellipse(68, 20, 5, 5)),
      body(ellipse(50, 15, 6, 6)),
      body(ring(20, 54, 62)),
      mark(Path(50, 43).line(46, 47.5).line(50, 52).mirrored(50)),
   };
}

Drawing king() {
   return {
      body(Path(50, 52).line(38, 54).curve(41, 64, 37, 71, 31, 78).line(50, 78).mirrored(50)),
      body(ring(30, 79, 90)),
      body(ring(23, 72, 80.5)),
      // The cross and the crown
      body(Path(50, 7).line(43.5, 7).line(46, 13).line(37.5, 10.5).line(37.5, 23.5).line(46, 21).line(45, 30)
         .line(50, 30).mirrored(50)),
      body(Path(50, 24).curve(40, 24, 31, 27, 29, 37).line(50, 37).mirrored(50)),
      body(Path(50, 38).line(23, 38).curve(24, 48, 31, 53, 33, 60).line(50, 60).mirrored(50)),
      body(ring(29, 33, 42)),
      body(ring(22, 54, 62)),
   };
}

Drawing knight() {
   return {
      // The mane
      body(Path(47, 15).curve(58, 14, 66, 19, 70, 27).line(67, 29).curve(73, 33, 77, 40, 78, 47).line(74, 48)
         .curve(79, 54, 80, 60, 79, 66).line(75, 65).curve(77, 70, 76, 76, 74, 82).line(50, 82).points()),
      // The head and the neck
      body(Path(32, 82).curve(33, 70, 45, 64, 48, 53).curve(42, 57, 37, 57, 33, 59)
         .curve(31, 65, 24, 67, 19, 64).curve(14, 60, 15, 53, 20, 48).curve(26, 41, 29, 34, 35, 28)
         .line(37, 12).line(47, 21).curve(62, 26, 68, 50, 63, 82).points()),
      body(ring(27, 79, 90)),
      mark(ellipse(38, 37, 3, 3)),
      mark(ellipse(21.5, 55, 2, 2)),
   };
}

const Drawing& drawing(PieceType type) {
   // Ordered as PieceType
   static const std::array<Drawing, 6> all { knight(), bishop(), rook(), queen(), king(), pawn() };
   return all[type];
}

struct Palette {
   Rgb border, body, shadow, shine, mark;
};

constexpr Palette palettes[] = {
   { { 52, 42, 38 }, { 250, 245, 233 }, { 216, 201, 174 }, { 255, 255, 255 }, { 52, 42, 38 } },
   { { 18, 19, 26 }, { 66, 70, 86 },    { 43, 45, 58 },    { 122, 128, 150 }, { 226, 224, 214 } },
};

Rgb mix(Rgb a, Rgb b, double t) {
   const auto channel = [t](uint8_t x, uint8_t y) { return uint8_t(x + (y - x) * t + 0.5); };
   return { channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b) };
}

} // namespace

Bitmap render_piece(PieceType type, PieceColor color, int size) {
   if (size <= 0 || type >= PieceTypeNum || color >= NoColor) return {};

   const Palette& palette = palettes[color];
   const double scale = size / 100.0; // Pixels for each unit
   // Thinner lines would disappear on a small board
   const double border = std::max(2.6, 1.3 / scale);

   Canvas canvas{ size, size };
   for (const auto& [kind, shape]: drawing(type)) {
      const double shadow_width = border + std::min(4.5, 0.15 * (shape.right - shape.left));
      const auto to_pixel = [&](double v) { return std::clamp(int(v * scale), 0, size); };

      for (int y = to_pixel(shape.top - 1 / scale); y < to_pixel(shape.bottom + 2 / scale); ++y) {
         for (int x = to_pixel(shape.left - 1 / scale); x < to_pixel(shape.right + 2 / scale); ++x) {
            const Point p { (x + 0.5) / scale, (y + 0.5) / scale };
            const double distance = shape.distance(p);
            const double opacity = coverage(distance * scale);
            if (opacity <= 0) continue;
            if (kind == Part::Mark) {
               canvas.blend(x, y, palette.mark, opacity);
               continue;
            }
            const double inner = coverage((distance + border) * scale);
            Rgb fill = palette.body;
            if (inner > 0) {
               // The light comes from the left: a step to the right goes out of the shape
               // where it's in the shadow, a step to the left where it shines
               const double shadow = 1 - coverage(scale * shape.distance({ p.x + shadow_width, p.y + 0.2 * shadow_width }));
               const double shine = 1 - coverage(scale * shape.distance({ p.x - border - 1.8, p.y - border - 0.4 }));
               fill = mix(mix(fill, palette.shadow, shadow), palette.shine, shine * (1 - shadow));
            }
            canvas.blend(x, y, mix(palette.border, fill, inner), opacity);
         }
      }
   }
   // The color of the border is also around the piece, for when the picture is scaled
   return canvas.bitmap(palette.border);
}

Bitmap render_dot(int size) {
   if (size <= 0) return {};
   constexpr Rgb white { 255, 255, 255 };
   const Shape dot = Shape::line({ { size / 2.0, size / 2.0 } }, size * 0.3);
   Canvas canvas{ size, size };
   for (int y = 0; y < size; ++y) {
      for (int x = 0; x < size; ++x) canvas.blend(x, y, white, coverage(dot.distance({ x + 0.5, y + 0.5 })));
   }
   return canvas.bitmap(white);
}

} // namespace Chess
