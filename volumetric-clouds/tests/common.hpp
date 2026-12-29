// What several tests use.
#pragma once

#include <gtest/gtest.h>

#include <random>

#include "render.hpp"
#include "scene.hpp"

namespace nimbus::test {

// The start settings with textures that are quick to make.
inline Settings small() {
    Settings s;
    s.set(Id::ShapeSize, 32);
    s.set(Id::DetailSize, 16);
    s.set(Id::Steps, 48);
    s.set(Id::LightSteps, 4);
    return s;
}

// The same for any settings.
inline Settings smaller(Settings s) {
    s.set(Id::ShapeSize, 32);
    s.set(Id::DetailSize, 16);
    s.set(Id::Steps, std::min(s.whole(Id::Steps), 64));
    return s;
}

inline std::vector<Vec3> draw(Workshop& workshop, const Settings& settings, int width = 48, int height = 27) {
    return renderRows(workshop.scene(settings), width, height, 0, height, 4);
}

// The share of the pixels in which the clouds hide at least a tenth of what is behind them.
inline double covered(const Scene& scene, int width, int height) {
    int count = 0;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            Passage passage;
            lightOf(scene, x, y, width, height, &passage);
            count += passage.transmittance < 0.9;
        }
    return static_cast<double>(count) / (width * height);
}

// Every setting somewhere in its whole range.
inline Settings randomSettings(std::mt19937& random) {
    Settings settings;
    std::uniform_real_distribution<double> part(0, 1);
    for (const Setting& s : allSettings()) {
        const double which = part(random);
        double value = which < 0.1 ? s.smallest : which > 0.9 ? s.largest : s.smallest + (s.largest - s.smallest) * part(random);
        if (s.whole) value = std::round(value);
        settings.set(s.id, value);
    }
    return settings;
}

}  // namespace nimbus::test
