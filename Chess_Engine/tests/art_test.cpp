#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "debug.hpp"
#include "layout.hpp"
#include "lettering.hpp"
#include "piece_art.hpp"
#include "search.hpp"

// What the board draws, checked without opening a window

using namespace Chess;

static const std::vector<PieceType> kinds { Knight, Bishop, Rook, Queen, King, Pawn };
static const std::vector<PieceColor> colors { White, Black };
static const std::vector<Rgb> squares { light_square, dark_square };

static int opacity(const Bitmap& b, int x, int y) { return b.pixel(x, y)[3]; }

static double brightness(double r, double g, double b) { return 0.299 * r + 0.587 * g + 0.114 * b; }
static double brightness(Rgb c) { return brightness(c.r, c.g, c.b); }
static double brightness(const uint8_t* pixel) { return brightness(pixel[0], pixel[1], pixel[2]); }

static std::string name(PieceType kind, PieceColor color, int size) {
   return "kind " + std::to_string(kind) + ", color " + std::to_string(color) + ", size " + std::to_string(size);
}

// How different two shapes are, compared with the space taken by both together: from 0 to 1
template<class F, class G>
static double difference(int size, F&& a, G&& b) {
   double different = 0, together = 0;
   for (int y = 0; y < size; ++y) {
      for (int x = 0; x < size; ++x) {
         different += std::abs(a(x, y) - b(x, y));
         together += std::max(a(x, y), b(x, y));
      }
   }
   return different / together;
}

TEST(PieceArt, FitsInItsSquare) {
   for (const int size: { 20, 40, 41, 72, 200 }) {
      for (const PieceColor color: colors) {
         for (const PieceType kind: kinds) {
            const Bitmap b = render_piece(kind, color, size);
            ASSERT_EQ(b.width, size);
            ASSERT_EQ(b.height, size);
            ASSERT_EQ(b.rgba.size(), size_t(4 * size * size));
            const int margin = size / 20;
            double covered = 0;
            for (int y = 0; y < size; ++y) {
               for (int x = 0; x < size; ++x) {
                  covered += opacity(b, x, y) / 255.0;
                  if (std::min({ x, y, size - 1 - x, size - 1 - y }) < margin) {
                     ASSERT_EQ(opacity(b, x, y), 0) << name(kind, color, size) << " at " << x << ',' << y;
                  }
               }
            }
            EXPECT_GT(covered / (size * size), 0.12) << name(kind, color, size);
            EXPECT_LT(covered / (size * size), 0.50) << name(kind, color, size);
         }
      }
   }
}

TEST(PieceArt, KindsAreDifferent) {
   for (const int size: { 40, 200 }) {
      std::vector<Bitmap> all;
      for (const PieceType kind: kinds) all.push_back(render_piece(kind, White, size));
      for (size_t i = 0; i < all.size(); ++i) {
         for (size_t j = i + 1; j < all.size(); ++j) {
            const double d = difference(size,
               [&](int x, int y) { return opacity(all[i], x, y); }, [&](int x, int y) { return opacity(all[j], x, y); });
            EXPECT_GT(d, 0.25) << kinds[i] << " and " << kinds[j] << ", size " << size;
         }
      }
   }
}

// Everything is symmetric but the knight, which looks to the left
TEST(PieceArt, OnlyTheKnightHasASide) {
   constexpr int size = 100;
   for (const PieceType kind: kinds) {
      const Bitmap b = render_piece(kind, White, size);
      const double d = difference(size,
         [&](int x, int y) { return opacity(b, x, y); }, [&](int x, int y) { return opacity(b, size - 1 - x, y); });
      if (kind == Knight) EXPECT_GT(d, 0.2);
      else EXPECT_LT(d, 0.001) << kind;
   }
}

TEST(PieceArt, ColorsAreDifferent) {
   for (const PieceType kind: kinds) {
      for (const int size: { 40, 200 }) {
         const Bitmap white = render_piece(kind, White, size), black = render_piece(kind, Black, size);
         double white_sum = 0, black_sum = 0, count = 0;
         for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
               ASSERT_EQ(opacity(white, x, y), opacity(black, x, y)) << kind;
               if (opacity(white, x, y) < 255) continue;
               white_sum += brightness(white.pixel(x, y));
               black_sum += brightness(black.pixel(x, y));
               ++count;
            }
         }
         EXPECT_GT(white_sum / count, black_sum / count + 80) << name(kind, White, size);
      }
   }
}

TEST(PieceArt, IsVisibleOnBothSquares) {
   for (const int size: { 40, 200 }) {
      for (const PieceColor color: colors) {
         for (const PieceType kind: kinds) {
            const Bitmap b = render_piece(kind, color, size);
            for (const Rgb square: squares) {
               int count = 0, distinct = 0;
               for (int y = 0; y < size; ++y) {
                  for (int x = 0; x < size; ++x) {
                     if (opacity(b, x, y) < 255) continue;
                     ++count;
                     distinct += std::abs(brightness(b.pixel(x, y)) - brightness(square)) > 50;
                  }
               }
               // A white piece on a light square is mostly seen by its border
               EXPECT_GT(double(distinct) / count, 0.25) << name(kind, color, size) << ", square " << int(square.r);
            }
         }
      }
   }
}

TEST(PieceArt, EdgesAreSmooth) {
   for (const PieceType kind: kinds) {
      for (const int size: { 40, 200 }) {
         const Bitmap b = render_piece(kind, White, size);
         int partial = 0;
         for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) partial += opacity(b, x, y) > 0 && opacity(b, x, y) < 255;
         }
         // At least a pixel for each side of each row of the piece
         EXPECT_GT(partial, size) << name(kind, White, size);
      }
   }
}

// A large picture is the same drawing, not a stretched one
TEST(PieceArt, SizeDoesNotChangeTheDrawing) {
   constexpr int size = 80, factor = 3;
   for (const PieceType kind: kinds) {
      const Bitmap small = render_piece(kind, Black, size), large = render_piece(kind, Black, size * factor);
      const double d = difference(size,
         [&](int x, int y) { return double(opacity(small, x, y)); },
         [&](int x, int y) {
            double sum = 0;
            for (int i = 0; i < factor * factor; ++i) sum += opacity(large, factor * x + i % factor, factor * y + i / factor);
            return sum / (factor * factor);
         });
      EXPECT_LT(d, 0.01) << kind;
   }
}

TEST(PieceArt, ImpossibleRequests) {
   EXPECT_EQ(render_piece(King, White, 0).width, 0);
   EXPECT_TRUE(render_piece(King, White, -5).rgba.empty());
   EXPECT_TRUE(render_piece(NoType, White, 40).rgba.empty());
   EXPECT_TRUE(render_piece(King, NoColor, 40).rgba.empty());
   EXPECT_EQ(render_piece(King, White, 1).rgba.size(), 4u);
   EXPECT_TRUE(render_dot(0).rgba.empty());
}

TEST(PieceArt, Dot) {
   const Bitmap b = render_dot(60);
   EXPECT_EQ(opacity(b, 30, 30), 255);
   EXPECT_EQ(opacity(b, 30, 15), 0);
   EXPECT_EQ(opacity(b, 5, 5), 0);
}

TEST(Lettering, EveryCharacterIsWhole) {
   for (const int height: { 14, 23, 160 }) {
      const Bitmap b = render_alphabet(height);
      ASSERT_EQ(b.height, height);
      ASSERT_EQ(b.width, text_width(alphabet(), height));
      std::vector<std::vector<int>> seen;
      int start = 0;
      for (const char c: alphabet()) {
         const int width = char_width(c, height);
         ASSERT_GT(width, 0);
         std::vector<int> pixels { width };
         int strongest = 0;
         for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
               const int value = opacity(b, start + x, y);
               pixels.push_back(value);
               strongest = std::max(strongest, value);
               // Nothing is cut off: a large picture has some space around each character.
               // In a small one a line can end in the middle of the last pixel.
               const bool side = x == 0 || y == 0 || x == width - 1 || y == height - 1;
               ASSERT_FALSE(height == 160 && side && value > 0) << c << " at " << x << ',' << y;
            }
         }
         if (c == ' ') {
            EXPECT_EQ(strongest, 0);
         }
         else {
            EXPECT_GT(strongest, 120) << c << ", height " << height;
         }
         EXPECT_EQ(std::count(seen.begin(), seen.end(), pixels), 0) << c << " looks like another character";
         seen.push_back(pixels);
         start += width;
      }
   }
}

TEST(Lettering, UnknownCharacters) {
   EXPECT_EQ(alphabet()[alphabet_index('g')], 'g');
   EXPECT_EQ(alphabet()[alphabet_index('~')], '?');
   EXPECT_EQ(alphabet()[alphabet_index(char(200))], '?');
   EXPECT_EQ(text_width("a~", 20), text_width("a?", 20));
   EXPECT_EQ(text_width("", 20), 0);
   EXPECT_EQ(text_width("abc", 0), 0);
   EXPECT_TRUE(render_alphabet(0).rgba.empty());
}

TEST(Lettering, KeysLine) {
   EXPECT_EQ(keys_line(1000), "U undo   N new   S sides   F flip   +/- time: 1 s");
   EXPECT_NE(keys_line(50).find("time: 0.05 s"), std::string::npos);
   EXPECT_NE(keys_line(60'000).find("time: 60 s"), std::string::npos);
}

TEST(Layout, EverythingIsInTheWindow) {
   for (int width = 320; width <= 2600; width += 19) {
      for (int height = 360; height <= 1500; height += 23) {
         const Layout l{ width, height };
         const std::string size = std::to_string(width) + 'x' + std::to_string(height);
         ASSERT_GE(l.left, 0) << size;
         ASSERT_GE(l.top, 0) << size;
         ASSERT_LE(l.right(), width) << size;
         ASSERT_LE(l.second_line() + l.text, height) << size;
         ASSERT_GE(l.first_line(), l.bottom()) << size;
         ASSERT_GE(l.second_line(), l.first_line() + l.text) << size;
         // The space is used: another pixel for each square wouldn't fit
         ASSERT_TRUE(l.board_size() + 8 > width || l.bottom() - l.top + 8 + 4 * l.text > height) << size;
         ASSERT_GE(l.square, 40) << size;
         ASSERT_GE(l.text, 14) << size;
         ASSERT_LT(l.label, l.square / 2) << size;
      }
   }
}

TEST(Layout, TextsAreNotCutOff) {
   std::vector<std::string> lines {
      "Checkmate, white wins", "Draw: 50 moves without progress", "Draw: insufficient material",
   };
   for (int time = 50; time <= 60'000; time = time * 5 / 4) lines.push_back(keys_line(time));
   // The state of the game, and at its right the score
   for (const std::string state: { "Check! Your turn (white)   ", "Check! Your turn (black)   " }) {
      for (int plies = 1; plies < max_ply; ++plies) {
         lines.push_back(state + describe_score(mate_score - plies, White));
         lines.push_back(state + describe_score(mate_score - plies, Black));
      }
      for (int depth = 1; depth <= max_depth; ++depth) {
         for (const int score: { 0, 88, -444, 4044, -14044, 24444 }) {
            lines.push_back(state + describe_score(score, White) + " (depth " + std::to_string(depth) + ")");
         }
      }
   }
   // The smallest space found for each height of the text
   std::map<int, int> spaces;
   for (int width = 320; width <= 2600; width += 13) {
      for (int height = 360; height <= 1500; height += 11) {
         const Layout l{ width, height };
         const int space = l.board_size() - 2 * l.margin;
         const auto it = spaces.emplace(l.text, space).first;
         it->second = std::min(it->second, space);
      }
   }
   EXPECT_GT(spaces.size(), 20u);
   for (const auto& [height, space]: spaces) {
      for (const std::string& line: lines) ASSERT_LE(text_width(line, height), space) << line << ", height " << height;
   }
}

TEST(Layout, TinyWindow) {
   for (const int size: { 0, 1, 7, 30, 100 }) {
      const Layout l{ size, size };
      EXPECT_GE(l.square, 1);
      EXPECT_GE(l.text, 1);
   }
}
