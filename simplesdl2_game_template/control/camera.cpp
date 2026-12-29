#include "camera.hpp"

#include <algorithm>

namespace muster {

Camera::Camera(double worldWidth, double worldHeight, int width, int height)
    : worldWidth_(worldWidth), worldHeight_(worldHeight), width_(width), height_(height) {
    keepInside();
}

void Camera::resize(int width, int height) {
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    keepInside();
}

void Camera::move(double dx, double dy) {
    corner_.x += dx / zoom_;
    corner_.y += dy / zoom_;
    keepInside();
}

void Camera::zoom(double factor, Point pointer) {
    const Point fixed = toWorld(pointer);
    zoom_ = std::clamp(zoom_ * factor, farthest, nearest);
    corner_ = {fixed.x - pointer.x / zoom_, fixed.y - pointer.y / zoom_};
    keepInside();
}

Rect Camera::visible() const {
    const Point end = toWorld({static_cast<double>(width_), static_cast<double>(height_)});
    return {corner_.x, corner_.y, end.x, end.y};
}

// The window never leaves the world; a world that is smaller than the window stands in the middle.
void Camera::keepInside() {
    const auto keep = [](double corner, double shown, double world) {
        return shown >= world ? (world - shown) / 2 : std::clamp(corner, 0.0, world - shown);
    };
    corner_ = {keep(corner_.x, width_ / zoom_, worldWidth_), keep(corner_.y, height_ / zoom_, worldHeight_)};
}

}  // namespace muster
