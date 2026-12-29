// The renderer of the processor, the reference for the shaders.
#pragma once

#include <functional>
#include <vector>

#include "image.hpp"
#include "scene.hpp"

namespace nimbus {

// The linear light of the rows from `first` up to, but not including, `last`.
std::vector<Vec3> renderRows(const Scene& scene, int width, int height, int first, int last, int threads);

// Rows of a picture, from any renderer.
using RowSource = std::function<std::vector<Vec3>(int first, int last)>;
// Writes a picture in bands of a few rows. `goesOn` is asked before each band; if it says no, the file is removed and the
// result is false.
bool writePicture(const std::string& path, const Scene& scene, int width, int height, const RowSource& rows, const std::function<bool()>& goesOn);

}  // namespace nimbus
