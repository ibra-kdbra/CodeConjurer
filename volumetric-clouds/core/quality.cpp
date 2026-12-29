#include "quality.hpp"

#include <algorithm>

namespace nimbus {

void Quality::measured(double forAll) {
    if (forAll < 0) return;
    // Single slow pictures, for example while other programs work, do not count much.
    forAll_ = forAll_ < 0 ? forAll : forAll_ + (forAll - forAll_) * 0.3;
}

int Quality::perPixel(bool cameraMoves) {
    if (fixed_ > 0) return fixed_;
    if (forAll_ < 0) return current_;
    const double limit = cameraMoves ? moving : still;
    const auto time = [&](int perPixel) { return forAll_ / (perPixel * perPixel); };
    while (current_ < 4 && time(current_) > limit) current_ *= 2;
    // Finer only if there is some room, so that it does not change to and fro.
    while (current_ > 1 && time(current_ / 2) < 0.7 * limit) current_ /= 2;
    return current_;
}

int Quality::rowsAtOnce(int height) const {
    if (forAll_ <= 0) return 16;
    return static_cast<int>(std::clamp(height * still / forAll_, 4.0, static_cast<double>(std::max(4, height))));
}

}  // namespace nimbus
