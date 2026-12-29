#include "core/tracer.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <thread>
#include <utility>

#include <sys/stat.h>

namespace marble {

namespace {

// Calls row(y) for every row, in several threads.
template <class Row>
void everyRow(int height, int threads, const std::atomic<bool>* stop, const Row& row) {
    std::atomic<int> next{0};
    const auto work = [&] {
        for (int y = next++; y < height && !(stop != nullptr && *stop); y = next++) row(y);
    };
    std::vector<std::jthread> helpers;
    for (int i = 1; i < threads; ++i) helpers.emplace_back(work);
    work();
}

std::uint8_t* rowOf(Picture& picture, int y) {
    return picture.rgb.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) * 3;
}

// x and y in picture points; the middle of the first one is 0.5.
vec3 colourAt(const Scene& scene, const Picture& picture, real x, real y) {
    return scene.pictureAt(x * 2.0 / picture.width - 1.0, 1.0 - y * 2.0 / picture.height);
}

void put(std::uint8_t* out, const vec3& colour) {
    for (const real part : {colour.x, colour.y, colour.z}) {
        *out++ = static_cast<std::uint8_t>(clamp(part, 0.0, 1.0) * 255.0 + 0.5);
    }
}

}  // namespace

Picture tracePicture(const Scene& scene, int width, int height, int threads, const std::atomic<bool>* stop) {
    Picture picture;
    picture.width = width;
    picture.height = height;
    picture.rgb.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
    everyRow(height, threads, stop, [&](int y) {
        for (int x = 0; x < width; ++x) put(rowOf(picture, y) + x * 3, colourAt(scene, picture, x + 0.5, y + 0.5));
    });
    return picture;
}

Picture smoothPicture(const Scene& scene, int width, int height, int threads, const std::atomic<bool>* stop) {
    const Picture coarse = tracePicture(scene, width, height, threads, stop);
    Picture picture = coarse;
    everyRow(height, threads, stop, [&](int y) {
        for (int x = 0; x < width; ++x) {
            const std::uint8_t* own = coarse.at(x, y);
            int step = 0;
            for (const auto& [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)}) {
                const std::uint8_t* other = coarse.at(std::clamp(x + dx, 0, width - 1), std::clamp(y + dy, 0, height - 1));
                for (int part = 0; part < 3; ++part) step = std::max(step, std::abs(other[part] - own[part]));
            }
            if (step < 14) continue;
            // Four places that share neither a row nor a column.
            vec3 sum;
            for (const auto& [dx, dy] : {std::pair(0.125, 0.625), std::pair(0.375, 0.125), std::pair(0.625, 0.875), std::pair(0.875, 0.375)}) {
                sum += min(max(colourAt(scene, picture, x + dx, y + dy), 0.0), 1.0);
            }
            put(rowOf(picture, y) + x * 3, sum * 0.25);
        }
    });
    return picture;
}

void savePixmap(const Picture& picture, const std::string& path) {
    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        throw std::runtime_error("cannot write '" + path + "': " + std::strerror(errno));
    }
    bool good = std::fprintf(file, "P6\n%d %d\n255\n", picture.width, picture.height) > 0;
    good = std::fwrite(picture.rgb.data(), 1, picture.rgb.size(), file) == picture.rgb.size() && good;
    const int error = errno;
    if (std::fclose(file) != 0 || !good) {
        const std::string reason = std::strerror(good ? errno : error);
        struct stat facts {};
        if (::stat(path.c_str(), &facts) == 0 && S_ISREG(facts.st_mode)) {
            std::remove(path.c_str());  // a part of a picture is of no use
        }
        throw std::runtime_error("cannot write '" + path + "': " + reason);
    }
}

}  // namespace marble
