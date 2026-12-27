#pragma once

#include <string>

namespace Chess
{

//! The line about the keys of the board, and the thinking time of the engine.
std::string keys_line(int thinking_ms);

/*
  Where things are in a window, in pixels: the board is as large as possible, with two lines of text
  below it, and everything is centered.
*/
struct Layout {
   Layout(int width, int height);

   int board_size() const { return 8 * square; }
   int right() const { return left + board_size(); }
   int bottom() const { return top + board_size(); }
   // The two lines
   int first_line() const { return bottom() + margin; }
   int second_line() const { return first_line() + text + margin / 2; }

   int square, left, top;
   int text;   // Height of the text
   int label;  // The same for the names of the files and of the ranks
   int margin; // Between the text and what is around it
};

} // namespace Chess
