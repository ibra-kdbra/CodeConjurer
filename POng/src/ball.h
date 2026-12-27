// The flight of the ball: walls, paddles and the edges of the field.
#pragma once

#include "field.h"

#include <optional>

namespace pong {

struct Ball {
    double x = kFieldWidth / 2; // centre
    double y = kMiddle;
    double vx = 0; // units per second
    double vy = 0;
    bool missed = false; // behind the front of a paddle, where nothing can save it any more

    double speed() const;
};

// The centre of a paddle at the beginning and at the end of a step. Between them it moves evenly.
struct PaddleWay {
    double from = kMiddle;
    double to = kMiddle;
};

struct FlightEvents {
    int walls = 0;
    int hits = 0;
    std::optional<Side> out; // the side on which the ball has left the field completely
};

// Direction and speed after a hit. `offset` is the centre of the ball minus the centre of the paddle.
void bounceOff(Ball& ball, Side paddle, double offset);

// Moves the ball for `seconds`. It goes from one contact to the next, so neither its speed nor the length of the step
// can carry it through a wall or a paddle. The flight ends early when the ball leaves the field.
FlightEvents fly(Ball& ball, const PaddleWay& left, const PaddleWay& right, double seconds);

// The height at which a ball will cross the vertical line at `x`, with all reflections on the way.
double heightAt(const Ball& ball, double x);

} // namespace pong
