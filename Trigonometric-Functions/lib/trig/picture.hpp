// What the window shows and what is written to files: the legend, the graph with its axes, the unit circle and the reading.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "trig/drawing.hpp"
#include "trig/functions.hpp"
#include "trig/marks.hpp"
#include "trig/view.hpp"

namespace trig {

enum class Theme { Dark, Light };
enum class Animation { None, Trace, Circle };

struct Palette {
    Colour background;
    Colour panel;
    Colour grid;
    Colour axis;
    Colour text;
    Colour softText;
    Colour curves[6];
};
const Palette& paletteOf(Theme theme);

struct Settings {
    FunctionSet functions{std::vector<Function>{Function::Sin}};
    Unit unit = Unit::Radians;
    Theme theme = Theme::Dark;
    Animation animation = Animation::None;
    bool grid = true;  // with the asymptotes
    // An axis with angles in radians normally has marks at parts of pi. Limits written without pi ask for decimal numbers.
    bool decimalX = false;
    bool decimalY = false;
    View view;
};

/// What the numbers along the axes mean. The angle is on the x axis for sin, cos and tan, and on the y axis for the inverse functions. If both
/// kinds are visible the first one decides; in degrees there is a second scale then.
Meaning meaningOfX(const Settings& settings);
Meaning meaningOfY(const Settings& settings);
bool hasSecondScale(const Settings& settings);

/// The marks along the axes, as the picture has them.
Spacing marksOfX(const Settings& settings, const Frame& frame, double scale);
Spacing marksOfY(const Settings& settings, const Frame& frame, double scale);

struct Layout {
    struct Entry {
        Function function;
        Rect area;
    };
    double scale = 1;
    Rect legend;
    std::vector<Entry> entries;  // empty if there is no room
    bool longNames = false;
    Rect circle;                 // empty if there is no unit circle
    Rect plot;
};

/// Divides a picture. The scale is the size of text and lines; 2 for a screen with twice as many pixels.
Layout layOut(int width, int height, double scale, bool withCircle);

/// A place on the x axis at which values are read.
struct Cursor {
    /// A mark of the axis, whose value is known exactly.
    struct OnMark {
        Amount value;
        Meaning meaning = Meaning::Number;
        std::string text;
    };
    double place = 0;
    std::optional<OnMark> mark;
    std::optional<double> row;  // the mouse pointer also has a y, in pixels
};

struct ReadingLine {
    std::string text;
    std::optional<Function> function;
};

/// The coordinates and the value of each visible function. The numbers are rounded to what one pixel can show, and the values belong to the
/// rounded number, so that they can be checked with a calculator.
std::vector<ReadingLine> readingAt(const Settings& settings, const Frame& frame, const Cursor& cursor);

/// Seconds in which the moving point goes once through the visible part.
double periodOf(Animation animation);

struct HelpLine {
    const char* keys;
    const char* text;
};
const std::vector<HelpLine>& helpLines();

/// Things that only the window shows.
struct Extras {
    std::optional<Cursor> cursor;
    bool help = false;
    std::string message;
};

class Scene {
public:
    enum class Look { Bright, Faint };

    Scene(const Settings& settings, int width, int height, double scale);

    const Settings& settings() const { return settings_; }
    const Layout& layout() const { return layout_; }
    const Frame& frame() const { return frame_; }

    /// The complete picture at a moment of the animation.
    Drawing picture(double time) const;

    /// The same in parts, so that a window need not draw the curves again and again: first still(Bright) left of border(time) and
    /// still(Faint) right of it, then moving(time).
    Drawing still(Look look) const;
    int border(double time) const;
    std::vector<Item> moving(double time) const;
    std::vector<Item> extras(const Extras& extras) const;

    /// The visible part of the graph of each function, in pixels.
    const std::vector<Line>& curve(Function f) const { return curves_[index(f)]; }
    /// The x of the animation at this time, in the plane.
    double placeAt(double time) const;

private:
    void addAxes();
    void addAsymptotes();
    void addCurveLabels();
    void addLegend();
    void addCircle();
    void addCurves(std::vector<Item>& items, Look look, const Rect& clip) const;
    void addPoints(std::vector<Item>& items, const Cursor& cursor) const;
    void addReading(std::vector<Item>& items, const Cursor& cursor, std::optional<Point> beside) const;
    void addAngle(std::vector<Item>& items, double place) const;
    void addHelp(std::vector<Item>& items) const;
    bool claim(const Rect& room);

    Colour curveColour(Function f) const { return palette_.curves[index(f)]; }
    double units(double value) const { return value * layout_.scale; }

    Settings settings_;
    int width_;
    int height_;
    Layout layout_;
    Frame frame_;
    const Palette& palette_;
    std::vector<Line> curves_[6];
    std::vector<Item> below_;  // the curves are drawn between these two
    std::vector<Item> above_;
    std::vector<Rect> taken_;  // room of texts in the plot
};

}  // namespace trig
