#include "letters.h"

#include "unicode.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <unordered_map>

namespace hangman {
namespace {

// Paths are written on a grid where a capital letter is 14 high and a small one 10; descenders end at -4.
// Two numbers are the next point of the pen, and these signs change what follows:
//   /                      lift the pen
//   . x y                  a dot
//   a cx cy rx ry from to  an arc around (cx, cy), angles in degrees, 0 is right and 90 is up
//   o cx cy rx ry          a whole ellipse
//   c x1 y1 x2 y2 x y      a cubic curve from the present point
struct Drawing {
    char32_t character;
    float width;
    const char* path;
};

constexpr Drawing kDrawings[] = {
    // Digits
    {U'0', 9, "o 4.5 7 4.5 7"},
    {U'1', 6.4f, "0 11 3.4 14 3.4 0 / 0.4 0 6.4 0"},
    {U'2', 8.8f, "a 4.4 9.9 4.1 4.1 170 -35 0 0 8.8 0"},
    {U'3', 8.5f, "a 4.2 10.5 3.7 3.5 150 -90 a 4.2 3.5 4.3 3.5 90 -150"},
    {U'4', 9.6f, "7.2 0 7.2 14 0 4.4 9.6 4.4"},
    {U'5', 8.6f, "7.8 14 1.4 14 0.9 7.6 a 4.1 4.5 4.5 4.5 135 -145"},
    {U'6', 8.8f, "7.4 14 c 3.4 12.4 0.1 8.6 0.1 4.3 / o 4.4 4.3 4.3 4.3"},
    {U'7', 8.4f, "0 14 8.4 14 2.8 0"},
    {U'8', 8.8f, "o 4.4 10.7 3.6 3.3 / o 4.4 3.7 4.4 3.7"},
    {U'9', 8.8f, "o 4.4 9.7 4.3 4.3 / 8.7 9.7 c 8.7 5.4 5.4 1.6 1.4 0"},
    // Capitals
    {U'A', 10.4f, "0 0 5.2 14 10.4 0 / 1.9 5 8.5 5"},
    {U'B', 9, "0 0 0 14 4.8 14 a 4.8 10.7 3.4 3.3 90 -90 0 7.4 / 4.8 7.4 a 5 3.7 4 3.7 90 -90 0 0"},
    {U'C', 9.6f, "a 5.6 7 5.6 7 48 312"},
    {U'D', 10, "0 0 0 14 3.5 14 a 3.5 7 6.5 7 90 -90 0 0"},
    {U'E', 7.8f, "7.8 14 0 14 0 0 7.8 0 / 0 7.3 6.6 7.3"},
    {U'F', 7.6f, "7.6 14 0 14 0 0 / 0 7.1 6.2 7.1"},
    {U'G', 10.4f, "a 5.6 7 5.6 7 48 325 10.4 6.6 6.2 6.6"},
    {U'H', 9.6f, "0 0 0 14 / 9.6 0 9.6 14 / 0 7.3 9.6 7.3"},
    {U'I', 4.8f, "0 14 4.8 14 / 2.4 14 2.4 0 / 0 0 4.8 0"},
    {U'J', 7, "2.6 14 7 14 7 4 a 3.5 4 3.5 4 0 -160"},
    {U'K', 9, "0 0 0 14 / 9 14 0 5.2 / 3.2 8.3 9 0"},
    {U'L', 7.4f, "0 14 0 0 7.4 0"},
    {U'M', 12, "0 0 1 14 6 3.4 11 14 12 0"},
    {U'N', 9.8f, "0 0 0 14 9.8 0 9.8 14"},
    {U'O', 11.6f, "o 5.8 7 5.8 7"},
    {U'P', 8.6f, "0 0 0 14 4.6 14 a 4.6 10.3 4 3.7 90 -90 0 6.6"},
    {U'Q', 11.8f, "o 5.8 7 5.8 7 / 7.2 3.6 11.8 -1.2"},
    {U'R', 9, "0 0 0 14 4.6 14 a 4.6 10.3 4 3.7 90 -90 0 6.6 / 4.4 6.6 9 0"},
    {U'S', 8.8f, "a 4.4 10.5 4 3.5 35 270 a 4.4 3.5 4.4 3.5 90 -145"},
    {U'T', 10, "0 14 10 14 / 5 14 5 0"},
    {U'U', 9.6f, "0 14 0 4.8 a 4.8 4.8 4.8 4.8 180 360 9.6 14"},
    {U'V', 10.2f, "0 14 5.1 0 10.2 14"},
    {U'W', 14, "0 14 3.4 0 7 11 10.6 0 14 14"},
    {U'X', 9.4f, "0 0 9.4 14 / 0 14 9.4 0"},
    {U'Y', 9.8f, "0 14 4.9 6.8 9.8 14 / 4.9 6.8 4.9 0"},
    {U'Z', 9, "0 14 9 14 0 0 9 0"},
    // Small letters
    {U'a', 7.6f, "0.7 8.2 a 4 7 3.6 3 155 0 7.6 0 / 7.6 5.9 c 3 5.9 0 5.4 0 2.8 c 0 -0.9 5.4 -0.9 7.6 2.5"},
    {U'b', 8, "0 14 0 0 / o 4 5 4 5"},
    {U'c', 7.2f, "a 4.2 5 4.2 5 48 312"},
    {U'd', 8, "8 14 8 0 / o 4 5 4 5"},
    {U'e', 8, "0.1 5.3 8 5.3 a 4 5 4 5 4 312"},
    {U'f', 5.6f, "5.6 13.8 c 2.6 14.4 2 12.6 2 10.4 2 0 / 0 9.6 5 9.6"},
    {U'g', 8, "o 4 5 4 5 / 8 10 8 -0.4 a 4 -0.4 4 3.6 0 -150"},
    {U'h', 7.6f, "0 14 0 0 / 0 6 a 3.8 6 3.8 4 180 0 7.6 0"},
    {U'i', 0, ". 0 13.6 / 0 10 0 0"},
    {U'j', 2.4f, ". 2.4 13.6 / 2.4 10 2.4 -1.4 a 0 -1.4 2.4 2.6 0 -90"},
    {U'k', 7, "0 14 0 0 / 7 10 0 3.8 / 2.5 6 7 0"},
    {U'l', 2.6f, "0 14 0 2 a 2 2 2 2 180 270 2.6 0"},
    {U'm', 12, "0 10 0 0 / 0 6.5 a 3 6.5 3 3.5 180 0 6 0 / 6 6.5 a 9 6.5 3 3.5 180 0 12 0"},
    {U'n', 7.6f, "0 10 0 0 / 0 6 a 3.8 6 3.8 4 180 0 7.6 0"},
    {U'o', 8.4f, "o 4.2 5 4.2 5"},
    {U'p', 8, "0 10 0 -4 / o 4 5 4 5"},
    {U'q', 8, "8 10 8 -4 / o 4 5 4 5"},
    {U'r', 5, "0 10 0 0 / 0 5.5 c 0 8.6 2 10.4 5 9.8"},
    {U's', 6.8f, "a 3.5 7.5 3 2.5 35 270 a 3.4 2.5 3.4 2.5 90 -145"},
    {U't', 5.4f, "2 13 2 2.8 a 4.6 2.8 2.6 2.8 180 285 / 0 9.6 5 9.6"},
    {U'u', 7.6f, "0 10 0 4 a 3.8 4 3.8 4 180 360 / 7.6 10 7.6 0"},
    {U'v', 7.6f, "0 10 3.8 0 7.6 10"},
    {U'w', 11, "0 10 2.7 0 5.5 8 8.3 0 11 10"},
    {U'x', 7.4f, "0 0 7.4 10 / 0 10 7.4 0"},
    {U'y', 7.8f, "0 10 4 0.4 / 7.8 10 2.3 -4 0.4 -4"},
    {U'z', 7, "0 10 7 10 0 0 7 0"},
    // Punctuation
    {U' ', 2.4f, ""},
    {U'!', 0, ". 0 0.4 / 0 14 0 4.6"},
    {U'"', 3, "0 14 0 10 / 3 14 3 10"},
    {U'#', 9.6f, "1.8 0 3.8 14 / 5.8 0 7.8 14 / 0.6 9.4 9.6 9.4 / 0 4.6 9 4.6"},
    {U'$', 8.8f, "a 4.4 10.5 4 3.5 35 270 a 4.4 3.5 4.4 3.5 90 -145 / 4.4 16 4.4 -2"},
    {U'%', 11, "0.8 0 10.2 14 / o 2.4 11 2.4 3 / o 8.6 3 2.4 3"},
    {U'&', 9.6f, "9.6 0 2.4 9.4 c 0.4 12.4 2.6 14 4.6 14 c 7 14 8 11.4 6 9.6 c 4.4 8.2 0 7 0 3.6 c 0 -1.2 8 -1.8 9 6"},
    {U'\'', 0, "0 14 0 10"},
    {U'(', 2.6f, "2.6 16 c -0.9 11 -0.9 2 2.6 -3"},
    {U')', 2.6f, "0 16 c 3.5 11 3.5 2 0 -3"},
    {U'*', 6, "3 14 3 7 / 0 12.2 6 8.8 / 0 8.8 6 12.2"},
    {U'+', 8, "4 10.5 4 2.5 / 0 6.5 8 6.5"},
    {U',', 1.2f, "1.2 1 0 -2.8"},
    {U'-', 5, "0 6 5 6"},
    {U'.', 0, ". 0 0.4"},
    {U'/', 6, "0 -1.5 6 15"},
    {U':', 0, ". 0 0.6 / . 0 8.4"},
    {U';', 1.2f, "1.2 1 0 -2.8 / . 1.2 8.4"},
    {U'<', 7, "7 11.5 0 6.5 7 1.5"},
    {U'=', 8, "0 8.7 8 8.7 / 0 4.4 8 4.4"},
    {U'>', 7, "0 11.5 7 6.5 0 1.5"},
    {U'?', 7.4f, ". 3.6 0.4 / a 3.7 10.4 3.7 3.6 165 -50 c 4.4 6.4 3.6 6 3.6 4.4"},
    {U'@', 13.6f, "a 6.8 5.5 6.8 7.5 300 0 c 13.6 2 9.6 0.8 9.6 4 9.6 9 / o 6.8 5.5 2.8 3.4"},
    {U'[', 3, "3 16 0 16 0 -3 3 -3"},
    {U'\\', 6, "0 15 6 -1.5"},
    {U']', 3, "0 16 3 16 3 -3 0 -3"},
    {U'^', 6, "0 9 3 14 6 9"},
    {U'_', 8, "0 -2.5 8 -2.5"},
    {U'`', 2.6f, "0 14 2.6 11.4"},
    {U'{', 4, "4 16 c 0 16 3.4 8 0 6.5 c 3.4 5 0 -3 4 -3"},
    {U'|', 0, "0 16 0 -3"},
    {U'}', 4, "0 16 c 4 16 0.6 8 4 6.5 c 0.6 5 4 -3 0 -3"},
    {U'~', 8, "0 5.4 c 2.4 9.6 5.6 3 8 7"},
    {U'–', 7, "0 6 7 6"},
    {U'—', 12, "0 6 12 6"},
    {U'‘', 1.2f, "1.2 14 0 10.6"},
    {U'’', 1.2f, "1.2 14 0 10.6"},
    {U'‚', 1.2f, "1.2 1 0 -2.8"},
    {U'“', 4.4f, "1.2 14 0 10.6 / 4.4 14 3.2 10.6"},
    {U'”', 4.4f, "1.2 14 0 10.6 / 4.4 14 3.2 10.6"},
    {U'„', 4.4f, "1.2 1 0 -2.8 / 4.4 1 3.2 -2.8"},
    {U'‹', 4, "4 9 0 5 4 1"},
    {U'›', 4, "0 9 4 5 0 1"},
    {U'•', 3, "o 1.5 6 1.5 1.5 / o 1.5 6 0.6 0.6"},
    {U'…', 8.4f, ". 0 0.4 / . 4.2 0.4 / . 8.4 0.4"},
    {U'€', 10.4f, "a 6.4 7 5 7 48 312 / 0 8.6 7 8.6 / 0 5.6 6.4 5.6"},
    // Signs of Latin-1
    {U'¡', 0, ". 0 9.6 / 0 5.4 0 -4"},
    {U'¢', 7.2f, "a 4.2 5 4.2 5 48 312 / 4.6 12.4 4.6 -2.4"},
    {U'£', 8.2f, "7.8 11.4 a 5.1 11 2.7 3 10 180 c 2.4 5 2.8 2 0.2 0 8.2 0 / 0.2 6.8 6 6.8"},
    {U'¤', 8, "o 4 7 3 3 / 0 3 1.9 4.9 / 8 3 6.1 4.9 / 0 11 1.9 9.1 / 8 11 6.1 9.1"},
    {U'¥', 9.8f, "0 14 4.9 6.8 9.8 14 / 4.9 6.8 4.9 0 / 1.4 6 8.4 6 / 1.4 3 8.4 3"},
    {U'¦', 0, "0 15 0 8.5 / 0 4.5 0 -2"},
    {U'§', 6.5f, "6 12.4 c 5 15 0.6 14.6 0.8 11.8 c 1 9.4 6.5 8.6 6.5 5.4 c 6.5 3.6 4.6 3 3.4 3.4 / "
                 "3.1 9.8 c 1.6 10.2 0 9.2 0 7.4 c 0 4.4 5.7 3.6 5.7 0.8 c 5.7 -2 1.2 -2.2 0.5 0.4"},
    {U'¨', 3.6f, ". 0 12.8 / . 3.6 12.8"},
    {U'©', 14, "o 7 7 7 7 / a 7.3 7 3.2 3.6 50 310"},
    {U'ª', 5, "o 2.3 11.3 2.3 2.5 / 5 14 5 8.8 / 0 6.6 5 6.6"},
    {U'«', 8.4f, "4 9 0 5 4 1 / 8.4 9 4.4 5 8.4 1"},
    {U'¬', 8, "0 7.6 8 7.6 8 3.6"},
    {U'®', 14, "o 7 7 7 7 / 4.8 3.4 4.8 10.6 7.2 10.6 a 7.2 8.8 2 1.8 90 -90 4.8 7 / 7.2 7 9.4 3.4"},
    {U'¯', 5, "0 12.8 5 12.8"},
    {U'°', 4.4f, "o 2.2 11.8 2.2 2.2"},
    {U'±', 8, "4 11.6 4 4 / 0 7.8 8 7.8 / 0 1 8 1"},
    {U'´', 2.6f, "2.6 14 0 11.4"},
    {U'¶', 7, "7 -3 7 14 3.6 14 a 3.6 10.4 3.6 3.6 90 270 4.2 6.8 / 4.2 14 4.2 -3"},
    {U'·', 0, ". 0 6"},
    {U'¸', 3, "1.4 0 1 -1.4 c 3.4 -1.2 3.4 -4 0 -3.8"},
    {U'º', 5, "o 2.5 11.3 2.5 2.7 / 0 6.6 5 6.6"},
    {U'»', 8.4f, "0 9 4 5 0 1 / 4.4 9 8.4 5 4.4 1"},
    {U'¿', 7.4f, ". 3.8 9.6 / a 3.7 -0.4 3.7 3.6 -15 -230 c 3 3.6 3.8 4 3.8 5.6"},
    {U'×', 7, "0 3 7 10 / 0 10 7 3"},
    {U'÷', 8, "0 6.5 8 6.5 / . 4 10.6 / . 4 2.4"},
    // Latin letters that are not made of a base letter and an accent
    {U'ß', 7.8f, "0 0 0 10.6 a 3.3 10.6 3.3 3.4 180 -70 c 1.6 6.4 7.8 6.6 7.8 3 c 7.8 0 4.6 -0.4 2.6 0.3"},
    {U'ẞ', 8.6f, "0 0 0 10 c 0 13 2 14 4.4 14 7.8 14 4.2 8.4 c 9.6 9.2 9.8 0 4.8 0 c 3.8 0 3 0.2 2.4 0.6"},
    {U'Æ', 13.8f, "0 0 6.2 14 13.8 14 / 7.4 14 7.4 0 13.8 0 / 2.2 5 7.4 5 / 7.4 7.4 12.6 7.4"},
    {U'æ', 13.4f, "0.7 8.2 a 3.6 7 3.2 3 155 0 6.8 3 / 6.8 5.9 c 2.6 5.9 0 5.4 0 2.8 c 0 -0.9 5 -0.9 6.8 2.8 / "
                  "6.9 5.3 13.4 5.3 a 10 5 3.4 5 4 312"},
    {U'Ø', 11.6f, "o 5.8 7 5.8 7 / 0.6 -1 11 15"},
    {U'ø', 8.4f, "o 4.2 5 4.2 5 / 0.2 -1.2 8.2 11.2"},
    {U'Œ', 14.4f, "7.4 14 a 6 7 6 7 90 270 14.4 0 / 6 14 14.4 14 / 7.4 14 7.4 0 / 7.4 7.4 13.2 7.4"},
    {U'œ', 14.8f, "o 4 5 4 5 / 8 5.3 14.8 5.3 a 11.4 5 3.4 5 4 312"},
    {U'Þ', 8.4f, "0 0 0 14 / 0 11.2 4.6 11.2 a 4.6 7.4 3.8 3.8 90 -90 0 3.6"},
    {U'þ', 8, "0 14 0 -4 / o 4 5 4 5"},
    {U'Ð', 11.6f, "1.6 0 1.6 14 5.1 14 a 5.1 7 6.5 7 90 -90 1.6 0 / 0 7.3 5.6 7.3"},
    {U'Đ', 11.6f, "1.6 0 1.6 14 5.1 14 a 5.1 7 6.5 7 90 -90 1.6 0 / 0 7.3 5.6 7.3"},
    {U'ð', 8, "o 4 4.6 4 4.6 / 1.6 14 c 6 12.6 8 9 8 4.6 / 1 10.4 6.2 13.4"},
    {U'đ', 9.6f, "8 14 8 0 / o 4 5 4 5 / 4.6 12 9.6 12"},
    {U'Ħ', 12.4f, "1.4 0 1.4 14 / 11 0 11 14 / 1.4 7 11 7 / 0 10.8 12.4 10.8"},
    {U'ħ', 9, "1.4 14 1.4 0 / 1.4 6 a 5.2 6 3.8 4 180 0 9 0 / 0 12 5 12"},
    {U'ı', 0, "0 10 0 0"},
    {U'ĸ', 7, "0 10 0 0 / 7 10 0 3.8 / 2.5 6 7 0"},
    {U'Ł', 8.8f, "1.4 14 1.4 0 8.8 0 / 0 5.4 5.4 8.8"},
    {U'ł', 4, "1.6 14 1.6 2 a 3.6 2 2 2 180 270 4 0 / 0 6 3.4 8.6"},
    {U'Ŀ', 7.4f, "0 14 0 0 7.4 0 / . 5 7"},
    {U'ŀ', 3.4f, "0 14 0 2 a 2 2 2 2 180 270 2.6 0 / . 3.4 7"},
    {U'Ŋ', 9.6f, "0 0 0 14 / 0 9 a 4.8 9 4.8 5 180 0 9.6 0 a 7 -1 2.6 3 0 -90"},
    {U'ŋ', 7.6f, "0 10 0 0 / 0 6 a 3.8 6 3.8 4 180 0 7.6 -1.4 a 5.2 -1.4 2.4 2.6 0 -90"},
    {U'Ŧ', 10, "0 14 10 14 / 5 14 5 0 / 2 7 8 7"},
    {U'ŧ', 5.4f, "2 13 2 2.8 a 4.6 2.8 2.6 2.8 180 285 / 0 9.6 5 9.6 / 0 5.8 4.4 5.8"},
    {U'Ĳ', 14.6f, "0 14 4.8 14 / 2.4 14 2.4 0 / 0 0 4.8 0 / 10.2 14 14.6 14 14.6 4 a 11.4 4 3.2 4 0 -160"},
    {U'ĳ', 6.4f, ". 0 13.6 / 0 10 0 0 / . 6.4 13.6 / 6.4 10 6.4 -1.4 a 4 -1.4 2.4 2.6 0 -90"},
    {U'ŉ', 11, "1.2 14 0 10.6 / 3.4 10 3.4 0 / 3.4 6 a 7.2 6 3.8 4 180 0 11 0"},
    {U'ſ', 4.6f, "1 0 1 10.4 c 1 13.4 2.6 14.4 4.6 13.8"},
    {U'ȷ', 2.4f, "2.4 10 2.4 -1.4 a 0 -1.4 2.4 2.6 0 -90"},
    // Greek
    {U'Γ', 7.6f, "0 0 0 14 7.6 14"},
    {U'Δ', 10.8f, "0 0 5.4 14 10.8 0 0 0"},
    {U'Θ', 11.6f, "o 5.8 7 5.8 7 / 3.2 7 8.4 7"},
    {U'Λ', 10.4f, "0 0 5.2 14 10.4 0"},
    {U'Ξ', 8.6f, "0 14 8.6 14 / 1 7.2 7.6 7.2 / 0 0 8.6 0"},
    {U'Π', 9.6f, "0 0 0 14 9.6 14 9.6 0"},
    {U'Σ', 8.6f, "8.6 14 0 14 5 7.2 0 0 8.6 0"},
    {U'Φ', 11, "o 5.5 7 5.5 4.2 / 5.5 14 5.5 0"},
    {U'Ψ', 10.4f, "0 14 0 10 a 5.2 10 5.2 4.6 180 360 10.4 14 / 5.2 14 5.2 0"},
    {U'Ω', 11.6f, "0 0 4 0 c 4 1.6 0.4 3.6 0.4 8.2 a 5.8 8.2 5.4 5.8 180 0 c 11.2 3.6 7.6 1.6 7.6 0 11.6 0"},
    {U'α', 8.6f, "8.4 10 c 7.2 4 5.6 0 3.4 0 c -1.1 0 -1.1 10 3.4 10 c 6 10 6.6 1.4 8.6 0"},
    {U'β', 7.8f, "0 -4 0 10.5 a 3.4 10.5 3.4 3.5 180 -90 c 9.2 7.4 9.2 0 4 0 c 2 0 0.6 0.8 0 1.8"},
    {U'γ', 8, "0 10 c 2.6 10 4 4 4 -4 / 8 10 c 7 6 5 2 4 -0.4"},
    {U'δ', 8, "o 4 4.4 4 4.4 / 4.6 8.8 c 1 10.4 0.6 14 4 14 c 5.4 14 6.4 13.6 7 13"},
    {U'ε', 6.6f, "6.4 8.6 c 5.4 10.5 0.8 10.6 0.8 7.6 c 0.8 5.6 2.8 5.3 4.4 5.3 / "
                 "4.4 5.3 c 1.8 5.3 0 4.6 0 2.6 c 0 -0.7 5.4 -0.8 6.6 1.6"},
    {U'ζ', 6.2f, "0.6 14 6 14 c 2 10.5 0 7 0 3.6 c 0 -0.6 6.4 1 6.2 -1.8 c 6.1 -3.2 5 -4 4 -4"},
    {U'η', 7.6f, "0 10 0 0 / 0 6 a 3.8 6 3.8 4 180 0 7.6 -4"},
    {U'θ', 7.6f, "o 3.8 7 3.8 7 / 0 7 7.6 7"},
    {U'ι', 2.6f, "0 10 0 2 a 2 2 2 2 180 270 2.6 0"},
    {U'λ', 8, "0.6 14 c 2.6 14 3.2 12 4 10 8 0 / 4.4 9 0 0"},
    {U'μ', 7.6f, "0 10 0 -4 / 0 4 a 3.8 4 3.8 4 180 360 / 7.6 10 7.6 0"},
    {U'ξ', 6.2f, "5.8 14 c 1 14 0.6 10.4 1.8 9 c 2.6 8 4 8 5 8 / 5 8 c 2 8 0 6 0 3.6 c 0 -0.6 6.4 1 6.2 -1.8 "
                 "c 6.1 -3.2 5 -4 4 -4"},
    {U'π', 9, "0 10 9 10 / 2 10 2 0 / 7 10 7 0"},
    {U'σ', 9, "9 10 4 10 / o 4 5 4 5"},
    {U'ς', 6.8f, "6.8 8.6 c 5 11 0 10.4 0 5.2 c 0 0 6.4 2 6.2 -1.6 c 6 -3 5 -4 3.8 -4"},
    {U'τ', 7.6f, "0 10 7.6 10 / 3.8 10 3.8 2 c 3.8 0.4 4.6 0 6 0"},
    {U'υ', 7.6f, "0 10 0 4 a 3.8 4 3.8 4 180 360 7.6 10"},
    {U'φ', 9.6f, "o 4.8 5 4.8 5 / 4.8 13 4.8 -4"},
    {U'χ', 8, "0 10 8 -4 / 8 10 0 -4"},
    {U'ψ', 9.6f, "0 10 0 5 a 4.8 5 4.8 5 180 360 9.6 10 / 4.8 13 4.8 -4"},
    {U'ω', 11, "2.4 10 c -0.8 8 -0.8 0 2.8 0 c 5.2 0 5.5 2.6 5.5 5.4 / 5.5 5.4 c 5.5 2.6 5.8 0 8.2 0 "
               "c 11.8 0 11.8 8 8.6 10"},
    // Cyrillic
    {U'Б', 8.8f, "8 14 0 14 0 0 4.8 0 a 4.8 4 4 4 -90 90 0 8"},
    {U'Д', 11.2f, "0 -3 0 0 11.2 0 11.2 -3 / 1.6 0 c 3 3 3.2 8 3.2 14 9.2 14 9.2 0"},
    {U'Ж', 13, "6.5 14 6.5 0 / 0 14 5 7.2 0 0 / 13 14 8 7.2 13 0 / 5 7.2 8 7.2"},
    {U'И', 9.8f, "0 14 0 0 9.8 14 9.8 0"},
    {U'Л', 9.6f, "0 0 c 2.6 1 3 5 3 14 9.6 14 9.6 0"},
    {U'У', 9.2f, "0 14 5 4.8 / 9.2 14 3 0 0.8 0"},
    {U'Ц', 10.8f, "0 14 0 0 10.8 0 10.8 -3 / 9 14 9 0"},
    {U'Ч', 8.6f, "0 14 0 9 a 4.3 9 4.3 2.8 180 270 8.6 6.2 / 8.6 14 8.6 0"},
    {U'Ш', 12.4f, "0 14 0 0 12.4 0 12.4 14 / 6.2 14 6.2 0"},
    {U'Щ', 14, "0 14 0 0 14 0 14 -3 / 6.2 14 6.2 0 / 12.4 14 12.4 0"},
    {U'Ъ', 11, "0 14 2.8 14 2.8 0 7 0 a 7 4 4 4 -90 90 2.8 8"},
    {U'Ы', 12, "0 14 0 0 4.4 0 a 4.4 4 4 4 -90 90 0 8 / 12 14 12 0"},
    {U'Ь', 8.8f, "0 14 0 0 4.8 0 a 4.8 4 4 4 -90 90 0 8"},
    {U'Э', 9.6f, "a 4 7 5.6 7 132 -132 / 3 7.3 9.4 7.3"},
    {U'Є', 9.6f, "a 5.6 7 5.6 7 48 312 / 0.2 7.3 6.6 7.3"},
    {U'Ю', 14.4f, "0 14 0 0 / 0 7 4 7 / o 9.2 7 5.2 7"},
    {U'Я', 9, "9 0 9 14 4.4 14 a 4.4 10.3 4.2 3.7 90 270 9 6.6 / 4.6 6.6 0 0"},
    {U'Ґ', 7.6f, "0 0 0 14 7.6 14 7.6 16.6"},
    {U'Ђ', 10, "0 14 8.6 14 / 3.2 14 3.2 0 / 3.2 7 c 5 9.4 10 9.2 10 5 c 10 1.8 8.8 0 6.4 0"},
    {U'Ћ', 10, "0 14 8.6 14 / 3.2 14 3.2 0 / 3.2 7 c 5 9.4 10 9.2 10 5 10 0"},
    {U'Љ', 14, "0 0 c 2.2 1 2.6 5 2.6 14 7.4 14 7.4 0 10.2 0 a 10.2 4 3.8 4 -90 90 7.4 8"},
    {U'Њ', 13.8f, "0 0 0 14 / 7.2 14 7.2 0 10 0 a 10 4 3.8 4 -90 90 0 8"},
    {U'Џ', 9.6f, "0 14 0 0 9.6 0 9.6 14 / 4.8 0 4.8 -3"},
    {U'б', 8, "o 4 4.3 4 4.3 / 0 4.3 c 0 10 1.6 12 7.4 13.6"},
    {U'в', 7.2f, "0 0 0 10 4 10 a 4 7.7 2.7 2.3 90 -90 0 5.4 / 4 5.4 a 4.4 2.7 2.8 2.7 90 -90 0 0"},
    {U'г', 6, "0 0 0 10 6 10"},
    {U'д', 8.8f, "0 -2.6 0 0 8.8 0 8.8 -2.6 / 1.3 0 c 2.4 2 2.6 6 2.6 10 7.4 10 7.4 0"},
    {U'ж', 10.6f, "5.3 10 5.3 0 / 0 10 4 5.2 0 0 / 10.6 10 6.6 5.2 10.6 0 / 4 5.2 6.6 5.2"},
    {U'з', 6.6f, "a 3.2 7.6 2.8 2.4 150 -90 a 3.2 2.6 3.4 2.6 90 -150"},
    {U'и', 7.6f, "0 10 0 0 7.6 10 7.6 0"},
    {U'л', 7.6f, "0 0 c 2 0.6 2.4 4 2.4 10 7.6 10 7.6 0"},
    {U'м', 9.4f, "0 0 0.6 10 4.7 2.5 8.8 10 9.4 0"},
    {U'н', 7.4f, "0 10 0 0 / 7.4 10 7.4 0 / 0 5.3 7.4 5.3"},
    {U'п', 7.4f, "0 0 0 10 7.4 10 7.4 0"},
    {U'т', 7.6f, "0 10 7.6 10 / 3.8 10 3.8 0"},
    {U'ц', 8.6f, "0 10 0 0 8.6 0 8.6 -2.6 / 7.2 10 7.2 0"},
    {U'ч', 7.2f, "0 10 0 6.4 a 3.6 6.4 3.6 2.2 180 270 7.2 4.2 / 7.2 10 7.2 0"},
    {U'ш', 10.4f, "0 10 0 0 10.4 0 10.4 10 / 5.2 10 5.2 0"},
    {U'щ', 11.8f, "0 10 0 0 11.8 0 11.8 -2.6 / 5.2 10 5.2 0 / 10.4 10 10.4 0"},
    {U'ъ', 9, "0 10 2.4 10 2.4 0 5.9 0 a 5.9 2.9 3.1 2.9 -90 90 2.4 5.8"},
    {U'ы', 9.8f, "0 10 0 0 3.6 0 a 3.6 2.9 3.1 2.9 -90 90 0 5.8 / 9.8 10 9.8 0"},
    {U'ь', 6.8f, "0 10 0 0 3.7 0 a 3.7 2.9 3.1 2.9 -90 90 0 5.8"},
    {U'э', 7.4f, "a 3.2 5 4.2 5 132 -132 / 2.4 5.2 7.2 5.2"},
    {U'є', 7.2f, "a 4.2 5 4.2 5 48 312 / 0.2 5.2 5 5.2"},
    {U'ю', 11.6f, "0 10 0 0 / 0 5 3.2 5 / o 7.4 5 4.2 5"},
    {U'я', 7.2f, "7.2 0 7.2 10 3.4 10 a 3.4 7.4 3.2 2.6 90 270 7.2 4.8 / 3.8 4.8 0 0"},
    {U'ґ', 6, "0 0 0 10 6 10 6 12.4"},
    {U'ђ', 9, "1.4 14 1.4 0 / 1.4 6 a 5.2 6 3.8 4 180 0 9 -1.4 a 6.6 -1.4 2.4 2.6 0 -90 / 0 12 5 12"},
    {U'љ', 11.4f, "0 0 c 1.8 0.6 2.2 4 2.2 10 6 10 6 0 8.4 0 a 8.4 2.9 3 2.9 -90 90 6 5.8"},
    {U'њ', 11.2f, "0 0 0 10 / 5.8 10 5.8 0 8.2 0 a 8.2 2.9 3 2.9 -90 90 0 5.8"},
    {U'џ', 7.4f, "0 10 0 0 7.4 0 7.4 10 / 3.7 0 3.7 -2.6"},
};

// Characters that look like another one.
struct Lookalike {
    std::u32string_view characters;
    std::u32string_view drawnAs;
};

constexpr Lookalike kLookalikes[] = {
    {U"ΑΒΕΖΗΙΚΜΝΟΡΤΥΧ", U"ABEZHIKMNOPTYX"}, {U"κνορ", U"ĸvop"},
    {U"АВЕЗКМНОПРСТФХІЈЅ", U"ABE3KMHOΠPCTΦXIJS"}, {U"Г", U"Γ"},
    {U"аекорсухфіјѕћ", U"aeĸopcyxφijsħ"}, {U"µ", U"μ"},
    {U"\u2010\u2011\u2012\u2212", U"--––"}, {U"\u00A0\u2009\u202F", U"   "},
    {U"\u2032\u2033", U"'\""},
};

struct SmallDigit {
    char32_t character;
    const char* digits; // drawn at the top; a slash puts what follows at the bottom
};

constexpr SmallDigit kSmallDigits[] = {{U'¹', "1"}, {U'²', "2"}, {U'³', "3"}, {U'¼', "1/4"}, {U'½', "1/2"}, {U'¾', "3/4"}};

enum class Place { Above, Below, RightAbove, RightBelow };

// Accents. For Above, y = 0 is the top of the letter; for Below it is the base line. x = 0 is the middle of the
// letter, or its right end.
struct Mark {
    char32_t mark;
    Place place;
    const char* path;
};

constexpr Mark kMarks[] = {
    {0x0300, Place::Above, "-1.8 4.2 1 1.8"},
    {0x0301, Place::Above, "1.8 4.2 -1 1.8"},
    {0x0302, Place::Above, "-2.4 1.8 0 4 2.4 1.8"},
    {0x0303, Place::Above, "-2.8 2 c -1.2 4.8 1.2 0.8 2.8 3.4"},
    {0x0304, Place::Above, "-2.5 2.6 2.5 2.6"},
    {0x0306, Place::Above, "a 0 4 2.4 2.2 180 360"},
    {0x0307, Place::Above, ". 0 3"},
    {0x0308, Place::Above, ". -2 3 / . 2 3"},
    {0x0309, Place::Above, "-1.4 3.7 c -0.8 4.6 1.4 4.6 1.4 3.3 c 1.4 2.5 0 2.7 0 1.6"},
    {0x030A, Place::Above, "o 0 3.2 1.6 1.6"},
    {0x030B, Place::Above, "0 4.2 -1.8 1.8 / 3 4.2 1.2 1.8"},
    {0x030C, Place::Above, "-2.4 4 0 1.8 2.4 4"},
    {0x030F, Place::Above, "-3 4.2 -1.2 1.8 / 0 4.2 1.8 1.8"},
    {0x0311, Place::Above, "a 0 1.8 2.4 2.2 180 0"},
    {0x0312, Place::Above, "0.8 4.4 -0.6 1.8"},
    {0x0313, Place::RightAbove, "2.8 0 1.6 -3.4"},
    {0x031B, Place::RightAbove, "-1.6 -1.6 c 1 -1.4 1.8 -0.4 1.4 1.2"},
    {0x0323, Place::Below, ". 0 -2.8"},
    {0x0324, Place::Below, ". -2 -2.8 / . 2 -2.8"},
    {0x0325, Place::Below, "o 0 -3 1.4 1.4"},
    {0x0326, Place::Below, "0.6 -2 -0.4 -4.4"},
    {0x0327, Place::Below, "0.2 0 -0.2 -1.4 c 2.4 -1.2 2.2 -4.2 -1.4 -3.8"},
    {0x0328, Place::RightBelow, "-0.6 0 c -3 -1.6 -2.2 -4.4 0.4 -3.6"},
    {0x032D, Place::Below, "-2.2 -4 0 -2 2.2 -4"},
    {0x032E, Place::Below, "a 0 -2 2.2 2 180 360"},
    {0x0330, Place::Below, "-2.6 -3.4 c -1.2 -1 1.2 -4.6 2.6 -2.4"},
    {0x0331, Place::Below, "-2.4 -2.8 2.4 -2.8"},
};

constexpr float kCapital = 14;
constexpr float kPen = 1.7f;       // thickness of the pen on the grid
constexpr float kDot = 1.36f;      // a dot is a little thicker than a line
constexpr float kSideSpace = 1.8f; // free space on each side of a letter

using Strokes = std::vector<std::vector<Point>>;

class PathReader {
public:
    explicit PathReader(const char* path) : at_(path) {}

    Strokes read() {
        while (skipBlanks()) {
            const char sign = *at_;
            if (sign == '/') {
                ++at_;
                lift();
            } else if (sign == '.' && at_[1] == ' ') {
                ++at_;
                lift();
                pen_.push_back(point());
                lift();
            } else if (sign == 'a') {
                ++at_;
                arc();
            } else if (sign == 'o') {
                ++at_;
                lift();
                const Point centre = point();
                const Point radius = point();
                sweep(centre, radius, 0, 360);
                lift();
            } else if (sign == 'c') {
                ++at_;
                curve();
            } else {
                pen_.push_back(point());
            }
        }
        lift();
        return std::move(strokes_);
    }

private:
    bool skipBlanks() {
        while (*at_ == ' ') {
            ++at_;
        }
        return *at_ != '\0';
    }

    // The numbers of the table are read by hand because std::strtof expects a comma in some languages.
    float number() {
        skipBlanks();
        const bool isNegative = *at_ == '-';
        at_ += isNegative ? 1 : 0;
        float value = 0;
        float place = 0;
        for (; (*at_ >= '0' && *at_ <= '9') || *at_ == '.'; ++at_) {
            if (*at_ == '.') {
                place = 1;
            } else if (place == 0) {
                value = value * 10 + static_cast<float>(*at_ - '0');
            } else {
                place /= 10;
                value += place * static_cast<float>(*at_ - '0');
            }
        }
        return isNegative ? -value : value;
    }

    Point point() {
        const float x = number();
        return {x, number()};
    }

    void lift() {
        if (!pen_.empty()) {
            strokes_.push_back(std::move(pen_));
        }
        pen_.clear();
    }

    void sweep(Point centre, Point radius, float from, float to) {
        const int steps = std::max(2, static_cast<int>(std::ceil(std::abs(to - from) / 10)));
        for (int i = 0; i <= steps; ++i) {
            const float degrees = from + (to - from) * static_cast<float>(i) / static_cast<float>(steps);
            const float angle = degrees * 3.14159265f / 180;
            pen_.push_back({centre.x + radius.x * std::cos(angle), centre.y + radius.y * std::sin(angle)});
        }
    }

    void arc() {
        const Point centre = point();
        const Point radius = point();
        const Point angles = point();
        sweep(centre, radius, angles.x, angles.y);
    }

    void curve() {
        const Point p0 = pen_.back();
        const Point p1 = point();
        const Point p2 = point();
        const Point p3 = point();
        constexpr int kSteps = 9;
        for (int i = 1; i <= kSteps; ++i) {
            const float t = static_cast<float>(i) / kSteps;
            const float s = 1 - t;
            const float w0 = s * s * s;
            const float w1 = 3 * s * s * t;
            const float w2 = 3 * s * t * t;
            const float w3 = t * t * t;
            pen_.push_back({w0 * p0.x + w1 * p1.x + w2 * p2.x + w3 * p3.x, w0 * p0.y + w1 * p1.y + w2 * p2.y + w3 * p3.y});
        }
    }

    const char* at_;
    std::vector<Point> pen_;
    Strokes strokes_;
};

// A letter on the grid, before it is brought to the size 1.
struct Shape {
    float width = 0;
    Strokes strokes;
    float top = 0;   // where accents above begin
    float below = 0; // the same for accents under the letter
};

void append(Strokes& strokes, const Strokes& more, float scale, Point offset) {
    for (const auto& stroke : more) {
        std::vector<Point> moved;
        for (const Point& p : stroke) {
            moved.push_back({p.x * scale + offset.x, p.y * scale + offset.y});
        }
        strokes.push_back(std::move(moved));
    }
}

class GlyphTable {
public:
    GlyphTable() {
        for (const Drawing& drawing : kDrawings) {
            Shape shape;
            shape.width = drawing.width;
            shape.strokes = PathReader(drawing.path).read();
            shapes_.emplace(drawing.character, std::move(shape));
        }
        for (const Lookalike& row : kLookalikes) {
            for (std::size_t i = 0; i < row.characters.size(); ++i) {
                shapes_.emplace(row.characters[i], shapes_.at(row.drawnAs[i]));
            }
        }
        for (const SmallDigit& row : kSmallDigits) {
            shapes_.emplace(row.character, smallDigits(row.digits));
        }
        for (const Mark& mark : kMarks) {
            marks_.emplace(mark.mark, &mark);
        }
        for (auto& [character, shape] : shapes_) {
            // Accents stand at the same height over all small letters and over all capitals.
            shape.top = character == foldCase(character) && !reachesCapitalHeight(shape) ? 10.0f : kCapital;
            glyphs_.emplace(character, finished(shape));
        }
        missing_ = finished({7, PathReader("0 0 0 14 7 14 7 0 0 0").read(), kCapital, 0});
    }

    const Glyph* find(char32_t character) {
        const auto found = glyphs_.find(character);
        if (found != glyphs_.end()) {
            return &found->second;
        }
        const Mark* mark = markFor(character);
        if (mark != nullptr) {
            // A mark that could not be joined with its letter is drawn over the letter before it.
            Glyph glyph;
            append(glyph.strokes, PathReader(mark->path).read(), 1 / kCapital,
                   {-(kSideSpace + 4) / kCapital, mark->place == Place::Above ? 10 / kCapital : 0});
            return &glyphs_.emplace(character, std::move(glyph)).first->second;
        }
        const auto shape = accented(character);
        return shape ? &glyphs_.emplace(character, finished(*shape)).first->second : nullptr;
    }

    const Glyph& missing() const { return missing_; }

private:
    static bool reachesCapitalHeight(const Shape& shape) {
        for (const auto& stroke : shape.strokes) {
            for (const Point& p : stroke) {
                if (stroke.size() > 1 && p.y > 13.5f) {
                    return true;
                }
            }
        }
        return false;
    }

    static Glyph finished(const Shape& shape) {
        Glyph glyph;
        glyph.advance = (shape.width + 2 * kSideSpace) / kCapital;
        append(glyph.strokes, shape.strokes, 1 / kCapital, {kSideSpace / kCapital, 0});
        return glyph;
    }

    Shape smallDigits(const char* digits) const {
        Shape shape;
        float y = 6.4f;
        for (; *digits != '\0'; ++digits) {
            if (*digits == '/') {
                append(shape.strokes, PathReader("0 0 6 14").read(), 1, {shape.width - 1, 0});
                shape.width += 3;
                y = 0;
                continue;
            }
            const Shape& digit = shapes_.at(static_cast<char32_t>(*digits));
            append(shape.strokes, digit.strokes, 0.54f, {shape.width, y});
            shape.width += digit.width * 0.54f;
        }
        return shape;
    }

    const Mark* markFor(char32_t mark) const {
        const auto found = marks_.find(mark);
        return found == marks_.end() ? nullptr : found->second;
    }

    std::optional<Shape> accented(char32_t character) const {
        const auto parts = splitAccent(character);
        if (!parts) {
            return std::nullopt;
        }
        char32_t base = parts->base;
        char32_t markName = parts->mark;
        const Mark* mark = markFor(markName);
        if (mark == nullptr) {
            return std::nullopt;
        }
        if (mark->place == Place::Above && (base == U'i' || base == U'і')) {
            base = U'ı';
        } else if (mark->place == Place::Above && base == U'j') {
            base = U'ȷ';
        }
        // In print the caron of tall letters is an apostrophe, and the cedilla of g sits above it.
        if (markName == 0x030C && (base == U'd' || base == U't' || base == U'l' || base == U'L')) {
            mark = markFor(0x0313);
        } else if (markName == 0x0327 && base == U'g') {
            mark = markFor(0x0312);
        }
        Shape shape;
        const auto found = shapes_.find(base);
        if (found != shapes_.end()) {
            shape = found->second;
        } else if (const auto inner = accented(base)) {
            shape = *inner;
        } else {
            return std::nullopt;
        }
        const bool isNarrow = shape.width < 4 && mark->place != Place::RightAbove;
        if (isNarrow) { // room for the accent
            const float shift = (4 - shape.width) / 2;
            Strokes moved;
            append(moved, shape.strokes, 1, {shift, 0});
            shape.strokes = std::move(moved);
            shape.width = 4;
        }
        const Strokes strokes = PathReader(mark->path).read();
        switch (mark->place) {
        case Place::Above:
            append(shape.strokes, strokes, 1, {shape.width / 2, shape.top});
            shape.top += 3.2f;
            break;
        case Place::Below:
            append(shape.strokes, strokes, 1, {shape.width / 2, shape.below});
            break;
        case Place::RightAbove:
            append(shape.strokes, strokes, 1, {shape.width, shape.top});
            shape.width += 2;
            break;
        case Place::RightBelow:
            append(shape.strokes, strokes, 1, {isNarrow ? shape.width - 1.4f : shape.width, 0});
            break;
        }
        return shape;
    }

    std::unordered_map<char32_t, Shape> shapes_;
    std::unordered_map<char32_t, const Mark*> marks_;
    std::unordered_map<char32_t, Glyph> glyphs_;
    Glyph missing_;
};

GlyphTable& table() {
    static GlyphTable instance;
    return instance;
}

template <typename Use> void forEachLetter(std::u32string_view text, Point start, float size, Use use) {
    float x = start.x;
    for (char32_t c : text) {
        const Glyph& glyph = glyphFor(c);
        use(glyph, Point{x, start.y});
        x += glyph.advance * size;
    }
}

} // namespace

bool hasGlyph(char32_t character) {
    return table().find(character) != nullptr;
}

const Glyph& glyphFor(char32_t character) {
    const Glyph* glyph = table().find(character);
    return glyph != nullptr ? *glyph : table().missing();
}

float penThickness(float size) {
    return std::max(1.1f, size * kPen / kCapital);
}

float textWidth(std::u32string_view text, float size) {
    float width = 0;
    for (char32_t c : text) {
        width += glyphFor(c).advance * size;
    }
    return width;
}

void drawText(Canvas& canvas, std::u32string_view text, Point start, float size, Color color) {
    const float pen = penThickness(size);
    forEachLetter(text, start, size, [&](const Glyph& glyph, Point origin) {
        for (const auto& stroke : glyph.strokes) {
            std::vector<Point> placed;
            placed.reserve(stroke.size());
            for (const Point& p : stroke) {
                placed.push_back({origin.x + p.x * size, origin.y - p.y * size});
            }
            canvas.path(placed, placed.size() == 1 ? pen * kDot : pen, color);
        }
    });
}

Box inkBox(std::u32string_view text, Point start, float size) {
    const float reach = penThickness(size) / 2;
    float left = 0;
    float right = 0;
    float top = 0;
    float bottom = 0;
    bool isFirst = true;
    forEachLetter(text, start, size, [&](const Glyph& glyph, Point origin) {
        for (const auto& stroke : glyph.strokes) {
            const float around = stroke.size() == 1 ? reach * kDot : reach;
            for (const Point& p : stroke) {
                const float x = origin.x + p.x * size;
                const float y = origin.y - p.y * size;
                left = isFirst ? x - around : std::min(left, x - around);
                right = isFirst ? x + around : std::max(right, x + around);
                top = isFirst ? y - around : std::min(top, y - around);
                bottom = isFirst ? y + around : std::max(bottom, y + around);
                isFirst = false;
            }
        }
    });
    return isFirst ? Box{start.x, start.y, 0, 0} : Box{left, top, right - left, bottom - top};
}

} // namespace hangman
