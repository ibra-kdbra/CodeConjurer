// The marks along an axis: where they are and what is written beside them.
//
// Curves are always drawn in the same plane, in which the length 1 is the number 1 and also the angle of one radian. The unit only
// changes what is written on the axes. So the marks know three meanings of a place in the plane.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "trig/functions.hpp"

namespace trig {

enum class Meaning { Number, Radians, Degrees };

double toPlane(Meaning meaning, double value);
double fromPlane(Meaning meaning, double place);

/// The distance of the large marks is up / down, or that times pi. Both are whole numbers, so every mark is as exact as a double can be:
/// the mark 1 between 0.8 and 1.2 is really 1.
struct Spacing {
    double up = 1;
    double down = 1;
    bool ofPi = false;
    int parts = 5;  // the small marks divide the distance of the large ones

    double size() const { return up / down * (ofPi ? pi : 1); }
    /// The small mark with this number; every one whose number is a multiple of parts is large.
    Amount at(double number) const { return {number * up / (down * parts), ofPi}; }
};

struct Mark {
    Amount value;
    double place = 0;  // in the plane
    bool large = false;
    double number = 0;
};

/// The smallest distance of the large marks that keeps them this many pixels apart, or three quarters of it if less than two would be visible.
/// The function says how much room a text needs.
Spacing chooseSpacing(Meaning meaning, double low, double high, double pixelsPerUnit, double distance,
                      const std::function<double(const std::string&)>& room, double smallDistance);

/// All marks from low to high in the plane, both ends included.
std::vector<Mark> marksBetween(const Spacing& spacing, Meaning meaning, double low, double high);

/// "2.5", "−3π/4" or "45°".
std::string markText(const Spacing& spacing, Meaning meaning, double number);

}  // namespace trig
