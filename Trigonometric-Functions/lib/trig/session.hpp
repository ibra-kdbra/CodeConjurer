// The state of the window without the window: what keys and mouse do.
#pragma once

#include <optional>
#include <string>

#include "trig/picture.hpp"

namespace trig {

/// The time of an animation. It depends on the clock only, not on the number of pictures that are drawn.
class AnimationClock {
public:
    /// The time that the animation has been running, without the pauses.
    double at(double now) const { return gone_ + (since_ && now > *since_ ? now - *since_ : 0); }
    bool running() const { return since_.has_value(); }
    void start(double now) {
        if (!since_) since_ = now;
    }
    void stop(double now) {
        gone_ = at(now);
        since_.reset();
    }
    void reset(double time) {
        gone_ = time;
        since_.reset();
    }

private:
    double gone_ = 0;
    std::optional<double> since_;
};

struct KeyPress {
    enum class Special { None, Left, Right, Up, Down, Home, Tab, Delete, Escape, F1, F12 };

    Special special = Special::None;
    char32_t character = 0;  // for ordinary keys, without regard to Shift
    bool shift = false;
    bool repeated = false;  // the key is held
};

class Session {
public:
    /// The settings at the start are also what "back to the first view" leads to. The time is that of the animation.
    Session(const Settings& settings, double time, double now);

    // All times are in seconds of the same clock, all places in pixels of the picture.
    void resize(int width, int height, double scale);
    void key(const KeyPress& key, double now);
    void movePointer(double x, double y, double now);
    void leave();
    void press(double x, double y, double now);
    void release();
    /// Positive steps zoom in.
    void wheel(double steps, bool onlyX, bool onlyY);

    const Settings& settings() const { return settings_; }
    Extras extras() const;
    double time(double now) const { return clock_.at(now); }
    /// True while pictures have to follow each other.
    bool animated() const { return settings_.animation != Animation::None && clock_.running(); }
    bool finished() const { return finished_; }

    /// True after something visible has changed, until takeChange() has been called.
    bool hasChanged() const { return changed_; }
    bool takeChange();
    /// Grows whenever more than the mouse pointer has changed, so that everything has to be drawn again.
    long long version() const { return version_; }
    /// True once after the key for writing a picture.
    bool takePictureWish();
    /// Shows a text until the next key or click.
    void tell(std::string message);

private:
    Rect plot() const { return layout_.plot; }
    void layOutAgain();
    void changeAll() {
        changed_ = true;
        ++version_;
    }
    void toggle(Function f);
    void toggleUnit();
    void nextMark(bool backwards);
    void nextPixel(int direction);
    void showStart();
    bool cursorIsVisible(const Cursor& cursor) const;

    Settings settings_;
    View start_;
    AnimationClock clock_;
    int width_ = 1;
    int height_ = 1;
    double scale_ = 1;
    Layout layout_;

    std::optional<Point> pointer_;
    bool dragging_ = false;
    double pressedAt_ = -1e9;
    Point pressedWhere_;
    std::optional<Cursor> chosen_;  // by a key; the mouse takes over when it moves

    bool help_ = false;
    bool finished_ = false;
    bool changed_ = true;
    long long version_ = 0;
    bool pictureWished_ = false;
    std::string message_;
};

}  // namespace trig
