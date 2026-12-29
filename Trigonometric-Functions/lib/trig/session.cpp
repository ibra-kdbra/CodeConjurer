#include "trig/session.hpp"

#include <algorithm>
#include <cmath>

namespace trig {

namespace {

constexpr double doubleClickTime = 0.4;
constexpr double doubleClickDistance = 5;
constexpr double wheelFactor = 1.2;
constexpr double keyFactor = 1.25;
constexpr double keyStep = 0.1;  // of the visible part

/// The same angle in the other unit. Multiples of 15 degrees stay exact.
Amount inDegrees(Amount radians) {
    const double degrees = radians.ofPi ? radians.value * 180 : radians.value * (180 / pi);
    const double nearest = std::nearbyint(degrees / 15) * 15;
    return {std::abs(degrees - nearest) <= 1e-12 * std::max(1.0, std::abs(degrees)) ? nearest : degrees, false};
}

}  // namespace

Session::Session(const Settings& settings, double time, double now) : settings_(settings), start_(settings.view) {
    clock_.reset(time);
    if (settings_.animation != Animation::None) clock_.start(now);
    message_ = "Press H to see all keys";
    layOutAgain();
}

void Session::layOutAgain() {
    layout_ = layOut(width_, height_, scale_, settings_.animation == Animation::Circle);
    changeAll();
}

void Session::resize(int width, int height, double scale) {
    if (width == width_ && height == height_ && scale == scale_) return;
    width_ = std::max(width, 1);
    height_ = std::max(height, 1);
    scale_ = scale;
    layOutAgain();
}

bool Session::takeChange() {
    const bool changed = changed_;
    changed_ = false;
    return changed;
}

bool Session::takePictureWish() {
    const bool wished = pictureWished_;
    pictureWished_ = false;
    return wished;
}

void Session::tell(std::string message) {
    message_ = std::move(message);
    changed_ = true;
}

bool Session::cursorIsVisible(const Cursor& cursor) const {
    const Frame frame = layView(settings_.view, plot());
    const double x = frame.pixelX(cursor.place);
    return x >= plot().x - 0.5 && x <= plot().right() + 0.5;
}

Extras Session::extras() const {
    Extras extras;
    extras.help = help_;
    extras.message = message_;
    if (chosen_) {
        if (cursorIsVisible(*chosen_)) extras.cursor = chosen_;
    } else if (pointer_ && plot().contains(pointer_->x, pointer_->y) && !dragging_) {
        Cursor cursor;
        cursor.place = layView(settings_.view, plot()).planeX(pointer_->x);
        cursor.row = pointer_->y;
        extras.cursor = cursor;
    }
    return extras;
}

void Session::toggle(Function f) { settings_.functions.flip(f); }

void Session::toggleUnit() {
    const bool toDegrees = settings_.unit == Unit::Radians;
    if (chosen_ && chosen_->mark && chosen_->mark->meaning != Meaning::Number) {
        // The cursor stays on the same angle and keeps its exact value.
        Cursor::OnMark& mark = *chosen_->mark;
        if (toDegrees) {
            mark.value = inDegrees(mark.value);
            mark.meaning = Meaning::Degrees;
        } else {
            mark.value = {mark.value.value / 180, true};
            mark.meaning = Meaning::Radians;
        }
        const Spacing one{1, 1, mark.value.ofPi, 12};
        const double number = mark.value.value * 12;
        if (mark.value.ofPi && std::abs(number - std::nearbyint(number)) < 1e-9)
            mark.text = markText(one, Meaning::Radians, std::nearbyint(number));
        else if (!mark.value.ofPi && std::nearbyint(mark.value.value) == mark.value.value)
            mark.text = markText({1, 1, false, 1}, Meaning::Degrees, mark.value.value);
        else
            chosen_->mark.reset();
    }
    settings_.unit = toDegrees ? Unit::Degrees : Unit::Radians;
}

void Session::nextMark(bool backwards) {
    if (plot().empty()) return;
    const Frame frame = layView(settings_.view, plot());
    // The same marks as in the picture, small ones included.
    const Cursor before = extras().cursor.value_or(Cursor{});
    const double from = extras().cursor ? before.place : settings_.view.x;
    const Meaning meaning = meaningOfX(settings_);
    const Spacing spacing = marksOfX(settings_, frame, scale_);
    const std::vector<Mark> marks = marksBetween(spacing, meaning, frame.left, frame.right());
    if (marks.empty()) return;
    // The first cursor of all may stand on the middle itself.
    const double tolerance = (extras().cursor ? 1e-3 : -1e-3) * toPlane(meaning, spacing.size()) / spacing.parts;
    const Mark* found = nullptr;
    if (backwards) {
        for (const Mark& mark : marks)
            if (mark.place < from - tolerance) found = &mark;
        if (!found) found = &marks.back();
    } else {
        for (auto mark = marks.rbegin(); mark != marks.rend(); ++mark)
            if (mark->place > from + tolerance) found = &*mark;
        if (!found) found = &marks.front();
    }
    Cursor cursor;
    cursor.place = found->place;
    cursor.mark = Cursor::OnMark{found->value, meaning, markText(spacing, meaning, found->number)};
    chosen_ = cursor;
}

void Session::nextPixel(int direction) {
    if (plot().empty()) return;
    const Frame frame = layView(settings_.view, plot());
    const auto now = extras().cursor;
    double x = plot().x + std::floor(plot().width / 2);
    if (now) x = std::floor(frame.pixelX(now->place) + 1e-6) + direction;
    // The middle of the pixel; at the edges the cursor stops.
    x = std::clamp(x, plot().x, plot().right() - 1);
    Cursor cursor;
    cursor.place = frame.planeX(x + 0.5);
    chosen_ = cursor;
}

void Session::showStart() { settings_.view = start_; }

void Session::key(const KeyPress& key, double now) {
    using Special = KeyPress::Special;
    changeAll();
    if (!key.repeated) message_.clear();
    char32_t c = key.character;
    if (c >= U'A' && c <= U'Z') c += U'a' - U'A';

    const Point middle{plot().x + plot().width / 2, plot().y + plot().height / 2};
    // These make sense again and again while the key is held.
    switch (key.special) {
        case Special::Left: settings_.view = moved(settings_.view, plot(), -plot().width * keyStep, 0); return;
        case Special::Right: settings_.view = moved(settings_.view, plot(), plot().width * keyStep, 0); return;
        case Special::Up: settings_.view = moved(settings_.view, plot(), 0, -plot().height * keyStep); return;
        case Special::Down: settings_.view = moved(settings_.view, plot(), 0, plot().height * keyStep); return;
        case Special::Tab: nextMark(key.shift); return;
        default: break;
    }
    switch (c) {
        case U'+':
        case U'=': settings_.view = zoomed(settings_.view, plot(), middle, 1 / keyFactor, 1 / keyFactor); return;
        case U'-': settings_.view = zoomed(settings_.view, plot(), middle, keyFactor, keyFactor); return;
        case U',': nextPixel(-1); return;
        case U'.': nextPixel(1); return;
        default: break;
    }
    // Everything else happens once, also if the key is held.
    if (key.repeated) return;
    switch (key.special) {
        case Special::Home: showStart(); return;
        case Special::Delete: settings_.functions.clear(); return;
        case Special::Escape: finished_ = true; return;
        case Special::F1: help_ = !help_; return;
        case Special::F12: pictureWished_ = true; return;
        default: break;
    }
    for (Function f : allFunctions)
        if (c == static_cast<char32_t>(keyOf(f))) return toggle(f);
    switch (c) {
        case U'n': settings_.functions.clear(); return;
        case U'u': toggleUnit(); return;
        case U'g': settings_.grid = !settings_.grid; return;
        case U'h': help_ = !help_; return;
        case U'q': finished_ = true; return;
        case U'0': showStart(); return;
        case U'm':
            settings_.animation = settings_.animation == Animation::None    ? Animation::Trace
                                  : settings_.animation == Animation::Trace ? Animation::Circle
                                                                            : Animation::None;
            clock_.reset(0);
            if (settings_.animation != Animation::None) clock_.start(now);
            layOutAgain();
            return;
        case U'p':
        case U' ':
            if (settings_.animation == Animation::None) {
                message_ = "Nothing moves. M starts an animation.";
            } else if (clock_.running()) {
                clock_.stop(now);
                message_ = "Paused. P goes on.";
            } else {
                clock_.start(now);
            }
            return;
        default: return;
    }
}

void Session::movePointer(double x, double y, double) {
    if (pointer_ && pointer_->x == x && pointer_->y == y) return;
    if (dragging_ && pointer_) {
        settings_.view = moved(settings_.view, plot(), pointer_->x - x, pointer_->y - y);
        changeAll();
    }
    pointer_ = Point{x, y};
    chosen_.reset();
    changed_ = true;
}

void Session::leave() {
    if (dragging_) return;  // the plane still follows the pointer
    if (pointer_) changed_ = true;
    pointer_.reset();
}

void Session::press(double x, double y, double now) {
    movePointer(x, y, now);
    changeAll();
    message_.clear();
    for (const Layout::Entry& entry : layout_.entries)
        if (entry.area.contains(x, y)) return toggle(entry.function);
    if (!plot().contains(x, y)) return;
    const bool twice = now - pressedAt_ < doubleClickTime && std::hypot(x - pressedWhere_.x, y - pressedWhere_.y) < doubleClickDistance * scale_;
    pressedWhere_ = {x, y};
    pressedAt_ = twice ? -1e9 : now;
    if (twice) {
        showStart();
        return;
    }
    dragging_ = true;
}

void Session::release() {
    if (dragging_) changed_ = true;
    dragging_ = false;
}

void Session::wheel(double steps, bool onlyX, bool onlyY) {
    if (!pointer_ || !plot().contains(pointer_->x, pointer_->y) || steps == 0) return;
    const double factor = std::pow(wheelFactor, -std::clamp(steps, -20.0, 20.0));
    settings_.view = zoomed(settings_.view, plot(), *pointer_, onlyY && !onlyX ? 1 : factor, onlyX && !onlyY ? 1 : factor);
    changeAll();
}

}  // namespace trig
