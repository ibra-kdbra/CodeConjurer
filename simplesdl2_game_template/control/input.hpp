// What a user does, without a word about where it comes from: a window, a script or a test.
#pragma once

#include <optional>
#include <string>

#include "muster/geometry.hpp"

namespace muster {

enum class Button { Left, Middle, Right };

// Letters and digits have the value of their character: static_cast<Key>('N').
enum class Key : int { Other = 0, Escape = 256, Delete, Help, Left, Right, Up, Down, Shift, Ctrl, Alt };
constexpr Key keyOf(char letterOrDigit) { return static_cast<Key>(letterOrDigit); }
std::optional<Key> keyNamed(const std::string& name);

struct Input {
    enum class Type { MouseMove, MouseDown, MouseUp, Wheel, KeyDown, KeyUp, FocusLost, Resize };
    Type type;
    Point place;  // of the mouse, in the window
    Button button = Button::Left;
    double turns = 0;  // of the wheel, positive = away from the user
    Key key = Key::Other;
    bool repeated = false;  // the key is held down
    int width = 0;          // of the window
    int height = 0;

    static Input move(Point place) { return {.type = Type::MouseMove, .place = place}; }
    static Input down(Button button, Point place) { return {.type = Type::MouseDown, .place = place, .button = button}; }
    static Input up(Button button, Point place) { return {.type = Type::MouseUp, .place = place, .button = button}; }
    static Input wheel(double turns, Point place) { return {.type = Type::Wheel, .place = place, .turns = turns}; }
    static Input press(Key key, bool repeated = false) { return {.type = Type::KeyDown, .place = {}, .key = key, .repeated = repeated}; }
    static Input lift(Key key) { return {.type = Type::KeyUp, .place = {}, .key = key}; }
    static Input focusLost() { return {.type = Type::FocusLost, .place = {}}; }
    static Input resize(int width, int height) { return {.type = Type::Resize, .place = {}, .width = width, .height = height}; }
};

}  // namespace muster
