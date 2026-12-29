// How the camera is flown.
#pragma once

#include <array>

#include "settings.hpp"
#include "vec.hpp"

namespace nimbus {

class Flight {
public:
    enum class Way { Forwards, Backwards, Left, Right, Up, Down, Count_ };

    void press(Way way, bool isDown) { held_[static_cast<std::size_t>(way)] = isDown; }
    void hurry(bool isDown) { hurries_ = isDown; }  // double speed
    void releaseAll();
    bool isMoving() const;  // a key is held

    // One step of the mouse wheel makes the camera faster or slower.
    void changeSpeed(double steps);
    double speed() const { return speed_; }  // units per second

    // Moves the camera in the settings. After a long pause it moves as if only longestStep had passed.
    void step(Settings& settings, double seconds);
    static constexpr double longestStep = 0.25;
    // Turns it by the same angle for each pixel in both directions, whatever the size of the window.
    static void turn(Settings& settings, double right, double down);
    static constexpr double degreesPerPixel = 0.2;

private:
    std::array<bool, static_cast<std::size_t>(Way::Count_)> held_{};
    bool hurries_ = false;
    double speed_ = 1;
    Vec3 rest_;  // what was lost when the position was rounded
};

// The sun after it has travelled along its way for so many degrees; 360 are a day.
void moveSun(Settings& settings, double degrees);

}  // namespace nimbus
