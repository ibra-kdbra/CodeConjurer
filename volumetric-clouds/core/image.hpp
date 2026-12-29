// Writing pictures piece by piece, so that a large one never has to be in memory as a whole.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "vec.hpp"

namespace nimbus {

enum class Format { Ppm, Png, Pfm };
// From the ending of the name. Throws std::invalid_argument for an unknown or not supported one.
Format formatOf(const std::string& path);
bool pngIsPossible();
std::string possibleEndings();

inline constexpr int longestSide = 16384;

// The file appears with finish(). Without it, or after an error, a file that was there before stays as it is.
class PictureFile {
public:
    // Throws std::runtime_error, like all functions here.
    PictureFile(const std::string& path, Format format, int width, int height);
    ~PictureFile();
    PictureFile(const PictureFile&) = delete;
    PictureFile& operator=(const PictureFile&) = delete;

    // PFM begins with the lowest row, the others with the highest.
    bool fromBelow() const;
    // The next rows. For PFM linear light, for the others values from 0 to 1; each row from left to right.
    void add(const std::vector<Vec3>& pixels);
    void finish();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace nimbus
