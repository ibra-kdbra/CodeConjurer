// Text as a picture, in a small bitmap alphabet of this project. Small letters are shown as capitals.
#pragma once

#include <string>
#include <vector>

#include "lanthorn/picture.h"

namespace lanthorn {

// White letters on a dark, half transparent ground. Each font pixel becomes `scale` pixels.
Picture text_picture(const std::vector<std::string>& lines, int scale = 2);

}  // namespace lanthorn
