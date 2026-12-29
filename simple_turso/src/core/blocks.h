// The block compression DXT1, DXT3 and DXT5 (also called BC1 to BC3), as described in the OpenGL extension
// EXT_texture_compression_s3tc.
#pragma once

#include <cstdint>

#include "lanthorn/picture.h"

namespace lanthorn {

// Writes width * height pixels of four bytes. `from` has byte_size(format, width, height) bytes.
void unpack_blocks(PixelFormat format, const std::uint8_t* from, int width, int height, std::uint8_t* to);

}  // namespace lanthorn
