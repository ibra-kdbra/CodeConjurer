// The graphs as lines in the picture.
#pragma once

#include <vector>

#include "trig/view.hpp"

namespace trig {

using Line = std::vector<Point>;

/// The visible part of a graph in pixels. The lines are at most a fifth of a pixel away from the exact curve. Each line is a connected part
/// of the graph: a new one begins where the graph left the picture or where a pole is. They end a few pixels outside the plot.
/// If there is more than one wave in two pixels, every column of pixels gets a line over all values that the function takes in it.
std::vector<Line> curveLines(Function f, const Frame& frame);

}  // namespace trig
