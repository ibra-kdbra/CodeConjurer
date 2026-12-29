// Which part of the world the window shows.
#pragma once

#include "muster/geometry.hpp"

namespace muster {

class Camera {
public:
    static constexpr double farthest = 0.0625;
    static constexpr double nearest = 4;

    Camera(double worldWidth, double worldHeight, int width, int height);

    void resize(int width, int height);
    void move(double dx, double dy);           // in pixels of the window
    void zoom(double factor, Point pointer);   // the place under the pointer stays there

    Point toWorld(Point window) const { return {corner_.x + window.x / zoom_, corner_.y + window.y / zoom_}; }
    Point toWindow(Point world) const { return {(world.x - corner_.x) * zoom_, (world.y - corner_.y) * zoom_}; }
    double zoom() const { return zoom_; }
    int width() const { return width_; }
    int height() const { return height_; }
    Rect visible() const;

private:
    void keepInside();

    double worldWidth_;
    double worldHeight_;
    int width_;
    int height_;
    double zoom_ = 1;
    Point corner_;
};

}  // namespace muster
