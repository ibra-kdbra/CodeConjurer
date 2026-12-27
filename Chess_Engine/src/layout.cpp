#include "layout.hpp"

#include <algorithm>
#include <cstdio>

#include "lettering.hpp"

namespace Chess
{

std::string keys_line(int thinking_ms) {
   char time[32];
   std::snprintf(time, sizeof time, "%.2g s", thinking_ms / 1000.0);
   return std::string("U undo   N new   S sides   F flip   +/- time: ") + time;
}

// The widest digit is the 4
static bool longest_lines_fit(int width, int height) {
   for (const std::string& line: {
      keys_line(400),
      std::string("Check! Your turn (white)   white mates in 144"),
      std::string("Check! Your turn (white)   +444.44 (depth 144)"),
   }) {
      if (text_width(line, height) > width) return false;
   }
   return true;
}

Layout::Layout(int width, int height) {
   constexpr int smallest = 14;
   // The largest text that is in proportion with the board, and that fits
   for (text = std::max(smallest, height / 24); ; --text) {
      margin = text / 3;
      const int below = 2 * text + 2 * margin + margin / 2;
      square = std::max(1, std::min(width, height - below) / 8);
      left = std::max(0, (width - board_size()) / 2);
      top = std::max(0, (height - below - board_size()) / 2);
      if (text <= smallest || (3 * text <= square && longest_lines_fit(board_size() - 2 * margin, text))) break;
   }
   label = std::clamp(square / 4, 11, std::max(11, text));
}

} // namespace Chess
