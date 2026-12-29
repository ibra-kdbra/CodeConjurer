#include "render.hpp"

#include "parallel.hpp"

namespace nimbus {

std::vector<Vec3> renderRows(const Scene& scene, int width, int height, int first, int last, int threads) {
    std::vector<Vec3> light(static_cast<std::size_t>(width) * static_cast<std::size_t>(last - first));
    parallel(last - first, threads, [&](int row) {
        Vec3* pixel = &light[static_cast<std::size_t>(row) * static_cast<std::size_t>(width)];
        for (int x = 0; x < width; ++x) *pixel++ = lightOf(scene, x, first + row, width, height);
    });
    return light;
}

bool writePicture(const std::string& path, const Scene& scene, int width, int height, const RowSource& rows, const std::function<bool()>& goesOn) {
    const Format format = formatOf(path);
    PictureFile file(path, format, width, height);
    const int band = std::clamp(262144 / width, 1, 64);
    for (int done = 0; done < height; done += band) {
        if (!goesOn()) return false;
        const int count = std::min(band, height - done);
        const int first = file.fromBelow() ? height - done - count : done;
        std::vector<Vec3> pixels = rows(first, first + count);
        if (file.fromBelow()) {
            // Inside of the band the lowest row comes first too.
            for (int row = 0; row < count / 2; ++row)
                std::swap_ranges(pixels.begin() + static_cast<std::ptrdiff_t>(row) * width, pixels.begin() + static_cast<std::ptrdiff_t>(row + 1) * width,
                                 pixels.begin() + static_cast<std::ptrdiff_t>(count - 1 - row) * width);
        }
        if (format != Format::Pfm)
            for (Vec3& p : pixels) p = developed(scene, p);
        file.add(pixels);
    }
    file.finish();
    return true;
}

}  // namespace nimbus
