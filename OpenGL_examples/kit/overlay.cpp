#include "kit/overlay.h"

#include <algorithm>
#include <cmath>

#include "kit/strokes.h"

namespace kit {

void Overlay::draw(glm::ivec2 size, Place place, const std::string& text) {
  if (text.empty() || size.x < 1 || size.y < 1) return;
  Panel& panel = panels_[place == Place::Above];
  // Letters of about a sixtieth of the window, but readable, and never wider or higher than the window.
  float height = std::clamp(float(size.y) / 60, 9.0f, 40.0f);
  const glm::vec2 one = textSize(1, text) + glm::vec2(4);
  height = std::min({height, float(size.x) / one.x, float(size.y) / one.y});
  if (panel.text != text || panel.height != height) {
    const float edge = std::max(1.0f, height * 0.9f);
    const glm::ivec2 room = glm::clamp(glm::ivec2(glm::ceil(textSize(height, text) + 2 * edge)), glm::ivec2(1), size);
    Image picture(room.x, room.y);
    for (size_t i = 3; i < picture.rgba.size(); i += 4) picture.rgba[i] = 150;
    drawText(picture, glm::vec2(edge), height, text, {255, 255, 255, 255}, std::max(1.1f, height / 8));
    panel = {text, height, textureFrom(picture), glm::vec2(room)};
  }
  const glm::vec2 share = 2.0f * panel.size / glm::vec2(size);
  const glm::vec2 corner = place == Place::Below ? glm::vec2(-1) : glm::vec2(-1, 1 - share.y);
  program_.set("corner", corner).set("extent", share).set("letters", panel.texture);
  glDisable(GL_DEPTH_TEST);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  drawBare(program_, GL_TRIANGLE_STRIP, 4);
  glDisable(GL_BLEND);
  glEnable(GL_DEPTH_TEST);
}

}  // namespace kit
