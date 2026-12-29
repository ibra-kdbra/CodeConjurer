// Drawings as files.
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "trig/drawing.hpp"
#include "trig/files.hpp"

namespace trig {

enum class PictureFormat { Png, Svg, Ppm };

/// False if the program was built without libpng.
bool canWritePng();

/// "png", "svg" or "ppm", in small or capital letters.
std::optional<PictureFormat> formatNamed(std::string_view name);

/// Writes everything but does not commit. False and a reason if the format is the problem; problems of the file come out of commit().
bool writePicture(const Drawing& drawing, PictureFormat format, OutputFile& file, std::string& error);

std::string toSvg(const Drawing& drawing);

}  // namespace trig
