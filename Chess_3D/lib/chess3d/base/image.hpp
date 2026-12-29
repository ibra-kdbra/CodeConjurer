// Picture files, written row by row so that a large picture never has to be in memory as a whole.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace base {

class OutputFile;

enum class ImageFormat { Png, Ppm };

/// Writes a picture with 8 bits each for red, green and blue.
class ImageWriter {
public:
    ImageWriter(OutputFile& file, ImageFormat format, int width, int height);
    /// The next rows from the top, 3 bytes for each pixel without gaps.
    void rows(const std::uint8_t* pixels, int count);
    /// To be called after the last row.
    void finish();

private:
    void chunk(std::string_view type, std::string_view data);

    OutputFile& file_;
    ImageFormat format_;
    std::size_t rowBytes_;
    std::vector<std::uint8_t> previous_;
    std::uint32_t adler_ = 1;
    // Bits of the compressed stream that do not fill a byte yet.
    std::uint32_t bits_ = 0;
    int bitCount_ = 0;
};

/// The checksum of PNG chunks.
std::uint32_t crc32(std::string_view data, std::uint32_t start = 0);

}  // namespace base
