// Letters made of straight strokes, drawn into a picture by the program itself.
#pragma once
#include <glm/glm.hpp>
#include <string>

#include "kit/image.h"

namespace kit {

// Draws a line with round ends. Coordinates are pixels, y points down.
void drawStroke(Image& image, glm::vec2 from, glm::vec2 to, float width, glm::u8vec4 colour);

// `origin` is the upper left corner of the text, `height` the height of a capital letter. '\n' starts a new line.
void drawText(Image& image, glm::vec2 origin, float height, const std::string& text, glm::u8vec4 colour,
              float width = 0);  // 0: a ninth of the height
glm::vec2 textSize(float height, const std::string& text);

}  // namespace kit
