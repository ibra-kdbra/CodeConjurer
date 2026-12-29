// How many pixels the clouds of the window get.
#pragma once

namespace nimbus {

// Chooses 100, 50 or 25 % of the resolution on each axis from the time that the clouds needed.
class Quality {
public:
    // Pixels of the picture on each axis for one pixel of the clouds: 1, 2 or 4. 0 means automatic.
    void choose(int perPixel) { fixed_ = perPixel; }
    int chosen() const { return fixed_; }
    // For the next picture. While the camera moves the time for it is shorter.
    int perPixel(bool cameraMoves);
    // A picture of the clouds with all pixels would take so long. A negative number means that it is not known.
    void measured(double forAll);
    // Rows of a picture with all pixels that can be calculated without holding up the window.
    int rowsAtOnce(int height) const;

    static constexpr double moving = 22;  // milliseconds
    static constexpr double still = 45;

private:
    int fixed_ = 0;
    int current_ = 4;
    double forAll_ = -1;  // milliseconds for a picture with all pixels
};

}  // namespace nimbus
