#include "lettering.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace Chess
{

namespace {

/*
  Capital letters go from 2 to 12, the small ones start from 5, and what is below the line ends at
  15. Each letter starts from 0 at its left, and takes the space that it needs.
*/
constexpr double cell_height = 16, thickness = 1.35, gap = 2.7;
using Lines = std::vector<Path>;

Path o(double x, double y, double rx, double ry) { return Path(x + rx, y).arc(x, y, rx, ry, 0, 360); }
// The round part of b, d, p...
Path bowl() { return o(3, 8.5, 3, 3.5); }
Path dot(double x, double y) { return Path(x, y); }

const std::vector<std::pair<char, Lines>>& letters() {
   static const std::vector<std::pair<char, Lines>> all {
      { 'a', { bowl(), Path(6, 5).line(6, 12) } },
      { 'b', { bowl(), Path(0, 2).line(0, 12) } },
      { 'c', { Path(5.3, 6.4).arc(3, 8.5, 3, 3.5, -40, -320) } },
      { 'd', { bowl(), Path(6, 2).line(6, 12) } },
      { 'e', { Path(0.1, 8.5).line(6, 8.5).arc(3, 8.5, 3, 3.5, 0, -315) } },
      { 'f', { Path(3.9, 2.1).curve(2, 1.7, 1.4, 2.8, 1.4, 4.5).line(1.4, 12), Path(0, 5.3).line(3.6, 5.3) } },
      { 'g', { bowl(), Path(6, 5).line(6, 12).curve(6, 14.4, 4.6, 15, 3, 15).curve(2, 15, 1.2, 14.7, 0.6, 14.3) } },
      { 'h', { Path(0, 2).line(0, 12), Path(0, 8).arc(2.7, 7.7, 2.7, 2.7, 180, 360).line(5.4, 12) } },
      { 'i', { Path(0, 5.2).line(0, 12), dot(0, 2.6) } },
      { 'j', { Path(2, 5.2).line(2, 13).curve(2, 14.6, 1.2, 15, 0, 15), dot(2, 2.6) } },
      { 'k', { Path(0, 2).line(0, 12), Path(4.8, 5).line(0, 9.3), Path(1.9, 7.7).line(5.2, 12) } },
      { 'l', { Path(0, 2).line(0, 10).curve(0, 11.8, 0.8, 12.2, 1.9, 11.8) } },
      { 'm', { Path(0, 5).line(0, 12), Path(0, 8).arc(2.2, 7.4, 2.2, 2.4, 180, 360).line(4.4, 12),
         Path(4.4, 8).arc(6.6, 7.4, 2.2, 2.4, 180, 360).line(8.8, 12) } },
      { 'n', { Path(0, 5).line(0, 12), Path(0, 8).arc(2.7, 7.7, 2.7, 2.7, 180, 360).line(5.4, 12) } },
      { 'o', { bowl() } },
      { 'p', { bowl(), Path(0, 5).line(0, 15) } },
      { 'q', { bowl(), Path(6, 5).line(6, 15) } },
      { 'r', { Path(0, 5).line(0, 12), Path(0, 8.2).curve(0, 6, 1.5, 4.8, 3.4, 5.1) } },
      { 's', { Path(4.6, 6.2).curve(3.8, 4.5, 0.3, 4.6, 0.3, 6.7).curve(0.3, 9, 5, 8, 5, 10.2).curve(5, 12.5, 0.9, 12.5, 0, 10.6) } },
      { 't', { Path(1.5, 2.8).line(1.5, 10).curve(1.5, 11.8, 2.5, 12.2, 3.9, 11.8), Path(0, 5.3).line(3.7, 5.3) } },
      { 'u', { Path(0, 5).line(0, 9.3).arc(2.7, 9.3, 2.7, 2.7, 180, 0), Path(5.4, 5).line(5.4, 12) } },
      { 'v', { Path(0, 5).line(2.7, 12).line(5.4, 5) } },
      { 'w', { Path(0, 5).line(2, 12).line(4.2, 5.5).line(6.4, 12).line(8.4, 5) } },
      { 'x', { Path(0, 5).line(5, 12), Path(5, 5).line(0, 12) } },
      { 'y', { Path(0, 5).line(2.8, 11.8), Path(5.6, 5).line(2.4, 13).curve(1.9, 14.5, 1.2, 15.1, 0, 14.9) } },
      { 'z', { Path(0, 5).line(4.8, 5).line(0, 12).line(4.9, 12) } },

      { 'A', { Path(0, 12).line(3.7, 2).line(7.4, 12), Path(1.3, 8.6).line(6.1, 8.6) } },
      { 'B', { Path(0, 6.7).line(3, 6.7).arc(3.4, 4.35, 2.3, 2.35, 90, -90).line(0, 2).line(0, 12).line(3.4, 12)
         .arc(3.6, 9.35, 2.6, 2.65, 90, -90) } },
      { 'C', { Path(7, 4).arc(4.2, 7, 4.2, 5, -45, -315) } },
      { 'D', { Path(0, 2).line(2.6, 2).arc(2.6, 7, 4.4, 5, -90, 90).line(0, 12).line(0, 2) } },
      { 'E', { Path(5.2, 2).line(0, 2).line(0, 12).line(5.2, 12), Path(0, 6.8).line(4.5, 6.8) } },
      { 'F', { Path(5.2, 2).line(0, 2).line(0, 12), Path(0, 6.9).line(4.5, 6.9) } },
      { 'G', { Path(7, 4).arc(4.2, 7, 4.2, 5, -45, -345).line(8.3, 7.4).line(5, 7.4) } },
      { 'H', { Path(0, 2).line(0, 12), Path(6.4, 2).line(6.4, 12), Path(0, 6.8).line(6.4, 6.8) } },
      { 'I', { Path(0, 2).line(0, 12) } },
      { 'J', { Path(3.8, 2).line(3.8, 9.2).curve(3.8, 12.6, 1, 12.5, 0, 11.3) } },
      { 'K', { Path(0, 2).line(0, 12), Path(5.9, 2).line(0, 8), Path(2.4, 5.7).line(6.2, 12) } },
      { 'L', { Path(0, 2).line(0, 12).line(4.9, 12) } },
      { 'M', { Path(0, 12).line(0, 2).line(4, 8.6).line(8, 2).line(8, 12) } },
      { 'N', { Path(0, 12).line(0, 2).line(6.5, 12).line(6.5, 2) } },
      { 'O', { o(4.4, 7, 4.4, 5) } },
      { 'P', { Path(0, 12).line(0, 2).line(3.2, 2).arc(3.2, 4.8, 2.8, 2.8, -90, 90).line(0, 7.6) } },
      { 'Q', { o(4.4, 7, 4.4, 5), Path(5.4, 9.2).line(8.3, 12.6) } },
      { 'R', { Path(0, 12).line(0, 2).line(3.2, 2).arc(3.2, 4.7, 2.7, 2.7, -90, 90).line(0, 7.4), Path(3, 7.4).line(6.2, 12) } },
      { 'S', { Path(5.8, 3.6).curve(4.8, 1.2, 0.4, 1.3, 0.4, 4.4).curve(0.4, 7.7, 6.2, 6.2, 6.2, 9.3)
         .curve(6.2, 12.9, 1, 12.8, 0, 9.9) } },
      { 'T', { Path(0, 2).line(6.8, 2), Path(3.4, 2).line(3.4, 12) } },
      { 'U', { Path(0, 2).line(0, 8.8).arc(3.2, 8.8, 3.2, 3.2, 180, 0).line(6.4, 2) } },
      { 'V', { Path(0, 2).line(3.6, 12).line(7.2, 2) } },
      { 'W', { Path(0, 2).line(2.6, 12).line(5.3, 3).line(8, 12).line(10.6, 2) } },
      { 'X', { Path(0, 2).line(6.4, 12), Path(6.4, 2).line(0, 12) } },
      { 'Y', { Path(0, 2).line(3.4, 7.2).line(6.8, 2), Path(3.4, 7.2).line(3.4, 12) } },
      { 'Z', { Path(0, 2).line(6.2, 2).line(0, 12).line(6.4, 12) } },

      { '0', { o(3.1, 7, 3.1, 5) } },
      { '1', { Path(0, 4.2).line(2.6, 2).line(2.6, 12) } },
      { '2', { Path(0.3, 4.6).arc(3, 4.8, 2.8, 2.8, 190, 385).line(0, 12).line(6, 12) } },
      { '3', { Path(0.4, 3.6).arc(2.8, 4.4, 2.5, 2.4, 205, 450).arc(2.8, 9.3, 3, 2.7, -90, 150) } },
      { '4', { Path(4.5, 12).line(4.5, 2).line(0, 9).line(6.3, 9) } },
      { '5', { Path(5.2, 2).line(0.8, 2).line(0.4, 6.4).arc(2.8, 8.7, 3.1, 3.3, 222, 505) } },
      { '6', { Path(4.9, 2).curve(2, 3.6, 0, 6, 0, 8.9).arc(3, 8.9, 3, 3.1, 180, 540) } },
      { '7', { Path(0, 2).line(5.8, 2).line(1.8, 12) } },
      { '8', { o(3, 4.35, 2.5, 2.35), o(3, 9.35, 3, 2.65) } },
      { '9', { Path(1.1, 12).curve(4, 10.4, 6, 8, 6, 5.1).arc(3, 5.1, 3, 3.1, 0, 360) } },

      { ' ', { } },
      { '.', { dot(0, 11.8) } },
      { ',', { Path(0.9, 11.6).line(0, 13.8) } },
      { ':', { dot(0, 6), dot(0, 11.8) } },
      { ';', { dot(0.9, 6), Path(0.9, 11.6).line(0, 13.8) } },
      { '!', { Path(0, 2).line(0, 8.6), dot(0, 11.8) } },
      { '?', { Path(0, 4.4).arc(2.6, 4.5, 2.5, 2.5, 185, 400).curve(3, 7, 2.6, 7.4, 2.6, 8.8), dot(2.6, 11.8) } },
      { '\'', { Path(0, 2).line(0, 4.6) } },
      { '"', { Path(0, 2).line(0, 4.6), Path(2.2, 2).line(2.2, 4.6) } },
      { '+', { Path(0, 7.8).line(5.6, 7.8), Path(2.8, 5).line(2.8, 10.6) } },
      { '-', { Path(0, 7.8).line(4, 7.8) } },
      { '=', { Path(0, 6.3).line(5.4, 6.3), Path(0, 9.3).line(5.4, 9.3) } },
      { '/', { Path(4.4, 1.6).line(0, 13.4) } },
      { '%', { Path(7, 2).line(1.4, 12), o(1.6, 4, 1.6, 2), o(6.8, 10, 1.6, 2) } },
      { '(', { Path(2.4, 1.2).curve(-0.8, 5, -0.8, 10, 2.4, 13.8) } },
      { ')', { Path(0, 1.2).curve(3.2, 5, 3.2, 10, 0, 13.8) } },
   };
   return all;
}

struct Glyph {
   std::vector<Shape> shapes;
   double left = 0, width = 0;
};

const std::vector<Glyph>& glyphs() {
   static const std::vector<Glyph> all = [] {
      std::vector<Glyph> res;
      for (const auto& [character, lines]: letters()) {
         Glyph glyph;
         double left = 1e9, right = -1e9;
         for (const Path& path: lines) {
            glyph.shapes.push_back(Shape::line(path.points(), thickness));
            left = std::min(left, glyph.shapes.back().left);
            right = std::max(right, glyph.shapes.back().right);
         }
         if (lines.empty()) left = 0, right = 2.6;
         glyph.left = left - (gap - thickness) / 2;
         glyph.width = right - left + gap - thickness;
         res.push_back(std::move(glyph));
      }
      return res;
   }();
   return all;
}

int pixel_width(const Glyph& glyph, int height) { return std::max(1, int(std::lround(glyph.width * height / cell_height))); }

} // namespace

const std::string& alphabet() {
   static const std::string all = [] {
      std::string res;
      for (const auto& letter: letters()) res += letter.first;
      return res;
   }();
   return all;
}

size_t alphabet_index(char c) {
   const size_t i = alphabet().find(c);
   return i != std::string::npos ? i : alphabet().find('?');
}

int char_width(char c, int height) { return height > 0 ? pixel_width(glyphs()[alphabet_index(c)], height) : 0; }

int text_width(const std::string& text, int height) {
   int res = 0;
   for (const char c: text) res += char_width(c, height);
   return res;
}

Bitmap render_alphabet(int height) {
   if (height <= 0) return {};
   constexpr Rgb white { 255, 255, 255 };
   const double scale = height / cell_height;
   Canvas canvas{ text_width(alphabet(), height), height };
   int start = 0;
   for (const Glyph& glyph: glyphs()) {
      const int width = pixel_width(glyph, height);
      // The width was rounded: what is left is divided between the two sides
      const double left = glyph.left + (glyph.width - width / scale) / 2;
      for (int y = 0; y < height; ++y) {
         for (int x = 0; x < width; ++x) {
            double distance = 1e9;
            for (const Shape& shape: glyph.shapes) {
               distance = std::min(distance, shape.distance({ left + (x + 0.5) / scale, (y + 0.5) / scale }));
            }
            canvas.blend(start + x, y, white, coverage(distance * scale));
         }
      }
      start += width;
   }
   return canvas.bitmap(white);
}

} // namespace Chess
