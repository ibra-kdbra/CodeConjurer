// Turns inputs into orders for a world.
#pragma once

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "camera.hpp"
#include "input.hpp"
#include "muster/world.hpp"

namespace muster {

class Commander {
public:
    struct Settings {
        int width = 1000;   // of the window
        int height = 1000;
        bool dragUnits = false;           // dragging a unit moves it, also without Alt
        std::string mapFile = "game.map";  // for Ctrl + S
    };
    Commander(World& world, const Settings& settings);

    // `now` is a time in seconds from any clock that does not go back.
    void handle(const Input& input, double now);
    // Time passes: the view moves while an arrow key is held.
    void pass(double seconds);

    World& world() { return world_; }
    const World& world() const { return world_; }
    const Camera& camera() const { return camera_; }
    Point pointer() const { return camera_.toWorld(pointer_); }  // in the world

    // Pictures are drawn between two steps, and a click hits what the picture shows: 0 = the step before, 1 = the last one.
    void setFraction(double fraction) { fraction_ = fraction; }
    Point shownPlace(const Unit& unit) const;
    // The units in the order in which they are drawn: those that move lie on top.
    std::vector<Unit> unitsFromBelow() const;

    const std::vector<UnitId>& selection() const { return selection_; }
    void select(std::vector<UnitId> units);
    // Creates a unit at the pointer or at the nearest free place and tells the user if there is none.
    std::optional<UnitId> create(const UnitSpec& spec, double now);
    // Something else for a key without Ctrl. It is called once when the key is pressed.
    void bind(Key key, std::function<void(Commander&, double now)> action) { bindings_[key] = std::move(action); }

    // For the picture. Rectangles are in the coordinates of the world.
    std::optional<Rect> area() const;  // that is being drawn to select units
    struct Draft {
        Rect wall;
        bool possible;
    };
    std::optional<Draft> draft() const;  // the wall that is being drawn
    struct Mark {
        Point place;
        double since;
    };
    const std::optional<Mark>& mark() const { return mark_; }  // of the last order
    static constexpr double markTime = 0.6;
    bool editing() const { return editing_; }
    bool paused() const { return paused_; }
    bool helpIsOpen() const { return helpIsOpen_; }
    bool wantsToEnd() const { return wantsToEnd_; }
    // Is something going on that changes the picture without any input?
    bool isBusy(double now) const;
    const std::string& message(double now) const;
    void say(const std::string& text, double now);
    // Why the last attempt to save the map did not succeed. Each error is given once: a script has nobody who reads the message.
    std::optional<std::string> takeSaveError() { return std::exchange(saveError_, std::nullopt); }

private:
    enum class Action { None, Press, Area, DragUnit, DrawWall, MoveView };

    void mouseDown(const Input& input, double now);
    void mouseUp(const Input& input, double now);
    void mouseMove(Point place);
    void keyDown(Key key, double now);
    void click();
    void startDragging();
    void cancel();
    void order(Point place, double now);
    void forgetRemoved();
    std::optional<Unit> unitAt(Point place) const;
    std::vector<UnitId> unitsIn(const Rect& area) const;
    Rect wallFrom(Point a, Point b) const;

    World& world_;
    Settings settings_;
    Camera camera_;
    double fraction_ = 1;
    std::vector<UnitId> selection_;
    std::array<std::vector<UnitId>, 10> groups_;
    std::map<Key, std::function<void(Commander&, double)>> bindings_;

    Point pointer_;  // in the window
    bool shift_ = false;
    bool ctrl_ = false;
    bool alt_ = false;
    std::array<bool, 4> arrows_{};  // left, right, up, down

    Action action_ = Action::None;
    Button actionButton_ = Button::Left;
    Point pressPlace_;  // in the window
    Point pressWorld_;
    std::optional<Unit> pressedUnit_;
    bool isDoubleClick_ = false;
    Point grip_;  // from the pointer to the centre of the unit in the hand
    double lastClick_ = -1e9;
    Point lastClickPlace_;

    std::optional<Mark> mark_;
    bool editing_ = false;
    bool paused_ = false;
    bool helpIsOpen_ = false;
    bool wantsToEnd_ = false;
    double lastEscape_ = -1e9;
    std::optional<std::string> saveError_;
    std::string message_;
    double messageEnd_ = 0;
};

}  // namespace muster
