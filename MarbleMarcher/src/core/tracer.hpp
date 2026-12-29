// Pictures of a scene, calculated by the processor.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "core/scene.hpp"

namespace marble {

struct Picture {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgb;  // rows from top to bottom

    const std::uint8_t* at(int x, int y) const {
        return rgb.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 3;
    }
};

// The result does not depend on the number of threads. If `stop` becomes true, the rest stays black.
Picture tracePicture(const Scene& scene, int width, int height, int threads = 1, const std::atomic<bool>* stop = nullptr);

// The same with smooth edges: where neighbouring points differ, more rays are followed.
Picture smoothPicture(const Scene& scene, int width, int height, int threads = 1, const std::atomic<bool>* stop = nullptr);

// Binary portable pixmap. Throws std::runtime_error if the file cannot be written completely.
void savePixmap(const Picture& picture, const std::string& path);

}  // namespace marble
