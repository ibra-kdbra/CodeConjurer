#include "kit/strokes.h"

#include <algorithm>
#include <cmath>

namespace kit {
namespace {

// Every glyph lies on a grid with ten rows: the base line is row 2, capitals reach row 9. Two digits are
// a point (column, row), the points of a word are joined, a blank lifts the pen.
struct Glyph {
  int width;
  const char* path;
};

constexpr int kBase = 2, kTop = 9;
constexpr float kUnits = kTop - kBase;  // height of a capital in grid units
constexpr float kLine = 13;             // distance of two lines
constexpr float kGap = 2;               // between two letters
constexpr float kSmall = 0.74f;         // small letters are small capitals
constexpr float kColumn = 5.5f;         // width of one place in a table, see walk()

const Glyph kUnknown{5, "0209595202"};

const Glyph kLetters[26] = {
    {6, "0206396662 0565"},
    {5, "02094958574606 4655534202"},
    {5, "5849190803124253"},
    {5, "02093957543202"},
    {5, "59090252 0646"},
    {5, "590902 0646"},
    {5, "58491908031242535535"},
    {5, "0902 5952 0656"},
    {2, "1912"},
    {5, "5953421203"},
    {5, "0902 5905 1652"},
    {5, "090252"},
    {6, "0209356962"},
    {5, "02095259"},
    {5, "190803124253584919"},
    {5, "02094958564505"},
    {5, "190803124253584919 3451"},
    {5, "02094958564505 3552"},
    {5, "584919080716465553421203"},
    {6, "0969 3932"},
    {5, "090312425359"},
    {6, "093269"},
    {8, "0922466289"},
    {5, "0952 0259"},
    {6, "093569 3532"},
    {5, "09590252"},
};

const Glyph kDigits[10] = {
    {5, "190803124253584919 1448"},
    {4, "072922 0242"},
    {5, "08194958560252"},
    {5, "0819495857465553421203 2646"},
    {5, "42490454"},
    {5, "590906465553421203"},
    {5, "5849190803124253554606"},
    {5, "095922"},
    {5, "190807164657584919 1605031242535546"},
    {5, "0312425358491908061555"},
};

Glyph glyphOf(char c) {
  if (c >= 'A' && c <= 'Z') return kLetters[c - 'A'];
  if (c >= 'a' && c <= 'z') return kLetters[c - 'a'];
  if (c >= '0' && c <= '9') return kDigits[c - '0'];
  switch (c) {
    case ' ': return {3, ""};
    case '.': return {2, "1212"};
    case ',': return {2, "1201"};
    case ':': return {2, "1313 1717"};
    case ';': return {2, "1717 1301"};
    case '!': return {2, "1212 1419"};
    case '?': return {5, "08194958573534 3232"};
    case '-': return {4, "0545"};
    case '+': return {4, "0545 2723"};
    case '=': return {4, "0646 0444"};
    case '_': return {5, "0151"};
    case '/': return {5, "0259"};
    case '\\': return {5, "0952"};
    case '|': return {2, "1911"};
    case '(': return {2, "29171422"};
    case ')': return {2, "09171402"};
    case '[': return {2, "29090222"};
    case ']': return {2, "09292202"};
    case '<': return {4, "480542"};
    case '>': return {4, "084502"};
    case '*': return {4, "2925 0846 0648"};
    case '%': return {6, "0269 1818 5353"};
    case '\'': return {2, "1917"};
    case '"': return {3, "0907 2927"};
    case '#': return {6, "1229 4259 0464 0767"};
    case '&': return {6, "6217182938370403123264"};
    case '~': return {4, "05163546"};
    case '^': return {4, "072947"};
    default: return kUnknown;
  }
}

template <typename Draw>
glm::vec2 walk(const std::string& text, float height, Draw draw) {
  const float unit = height / kUnits;
  glm::vec2 pen(0), size(0, height);
  int place = 0, blanks = 0;  // letters in this line; blanks right before this one
  float end = 0;              // of the last letter that is no blank
  for (const char c : text) {
    if (c == '\n') {
      pen = {0, pen.y + kLine * unit};
      size.y = pen.y + height;
      place = blanks = 0;
      end = 0;
      continue;
    }
    const Glyph glyph = glyphOf(c);
    // Letters have different widths. What follows on several blanks is a column of a table, which starts at the
    // same place in every line.
    if (c != ' ' && blanks > 1) pen.x = std::max(end + 4 * unit, float(place) * kColumn * unit);
    blanks = c == ' ' ? blanks + 1 : 0;
    ++place;
    const float scale = unit * (c >= 'a' && c <= 'z' ? kSmall : 1.0f);
    draw(glyph, pen, scale, unit);
    pen.x += float(glyph.width) * scale + kGap * unit;
    size.x = std::max(size.x, pen.x - kGap * unit);
    if (c != ' ') end = pen.x;
  }
  return size;
}

}  // namespace

void drawStroke(Image& image, glm::vec2 from, glm::vec2 to, float width, glm::u8vec4 colour) {
  const float reach = width / 2 + 1;
  const int left = std::max(0, int(std::floor(std::min(from.x, to.x) - reach)));
  const int right = std::min(image.width - 1, int(std::ceil(std::max(from.x, to.x) + reach)));
  const int top = std::max(0, int(std::floor(std::min(from.y, to.y) - reach)));
  const int bottom = std::min(image.height - 1, int(std::ceil(std::max(from.y, to.y) + reach)));
  const glm::vec2 along = to - from;
  const float square = glm::dot(along, along);
  for (int y = top; y <= bottom; ++y)
    for (int x = left; x <= right; ++x) {
      const glm::vec2 p(float(x) + 0.5f, float(y) + 0.5f);
      const float t = square > 0 ? std::clamp(glm::dot(p - from, along) / square, 0.0f, 1.0f) : 0.0f;
      const float cover = std::clamp(width / 2 + 0.5f - glm::distance(p, from + t * along), 0.0f, 1.0f);
      if (cover <= 0) continue;
      uint8_t* pixel = image.at(x, y);
      const float alpha = cover * float(colour.a) / 255;
      for (int i = 0; i < 3; ++i)
        pixel[i] = uint8_t(std::lround(float(pixel[i]) + (float(colour[i]) - float(pixel[i])) * alpha));
      pixel[3] = uint8_t(std::lround(float(pixel[3]) + (255 - float(pixel[3])) * alpha));
    }
}

void drawText(Image& image, glm::vec2 origin, float height, const std::string& text, glm::u8vec4 colour, float width) {
  if (width <= 0) width = height / 9;
  walk(text, height, [&](const Glyph& glyph, glm::vec2 pen, float scale, float unit) {
    auto point = [&](const char* digits) {
      const glm::vec2 grid(float(digits[0] - '0'), float(digits[1] - '0' - kBase));
      return origin + pen + glm::vec2(grid.x * scale, kUnits * unit - grid.y * scale);
    };
    for (const char* p = glyph.path; *p && p[1]; ++p) {
      if (*p == ' ') continue;
      // p stands on the first point of a word.
      glm::vec2 last = point(p);
      for (p += 2; *p && *p != ' '; p += 2) {
        const glm::vec2 next = point(p);
        drawStroke(image, last, next, width, colour);
        last = next;
      }
      if (!*p) break;
    }
  });
}

glm::vec2 textSize(float height, const std::string& text) {
  return walk(text, height, [](const Glyph&, glm::vec2, float, float) {});
}

}  // namespace kit
