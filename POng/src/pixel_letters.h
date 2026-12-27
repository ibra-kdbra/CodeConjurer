// Letters made of squares, seven high and five wide.
#pragma once

#include <array>
#include <string>

namespace pong {

constexpr int kLetterWidth = 5;
constexpr int kLetterHeight = 7;
constexpr int kLetterPitch = 6; // from the beginning of one letter to the next

// Seven rows from top to bottom, each with five characters: '#' is a square, '.' is empty.
using LetterRows = std::array<const char*, kLetterHeight>;

// Null for a character without a picture. There are capitals, digits, the blank and some punctuation.
const LetterRows* letterRows(char c);

// Width of a line of text in squares.
int widthInSquares(const std::string& text);

} // namespace pong
