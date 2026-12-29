// Pictures in memory and in files.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace kit {

// 8 bits each for red, green, blue and alpha; the first row is the top one.
struct Image {
  int width = 0, height = 0;
  std::vector<uint8_t> rgba;

  Image() = default;
  Image(int width, int height) : width(width), height(height), rgba(size_t(width) * size_t(height) * 4) {}
  uint8_t* at(int x, int y) { return &rgba[(size_t(y) * size_t(width) + size_t(x)) * 4]; }
  const uint8_t* at(int x, int y) const { return &rgba[(size_t(y) * size_t(width) + size_t(x)) * 4]; }
};

// Reads PNG or PPM (P3, P6), whatever the name says. Throws Error.
Image readImage(const std::string& path);
Image decodeImage(const std::vector<uint8_t>& bytes, const std::string& name);

// PNG, or PPM if the name ends with .ppm; "-" is standard output as PPM. The file gets its name only
// when it is complete. Throws Error.
void writeImage(const Image& image, const std::string& path);
std::vector<uint8_t> encodePng(const Image& image);
std::vector<uint8_t> encodePpm(const Image& image);

// Turns the picture upside down: OpenGL counts rows from below.
Image flipped(const Image& image);

}  // namespace kit
