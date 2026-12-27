#pragma once

#include <cstddef>
#include <string>

#include "shapes.hpp"

/*
  The letters of the board, drawn with lines like the pieces are. The height of a text goes from
  above the capital letters to below the letters like g or y.
*/

namespace Chess
{

//! What can be written.
const std::string& alphabet();
//! The position of a character in the alphabet, the one of the question mark if it isn't there.
size_t alphabet_index(char c);

//! The space taken by a character, in pixels.
int char_width(char c, int height);
int text_width(const std::string& text, int height);

//! All the characters of the alphabet in white, side by side in the same order.
Bitmap render_alphabet(int height);

} // namespace Chess
