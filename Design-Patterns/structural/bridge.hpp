#pragma once

#include "common/lesson.hpp"
#include "common/trace.hpp"

#include <iosfwd>
#include <string>
#include <vector>

/// Bridge: shapes on one side, ways of drawing on the other. Either side grows without the other.
namespace patterns::bridge {

/// A place on the canvas: columns to the right, rows downwards, both from 0.
struct Cell {
    int column = 0;
    int row = 0;
};

/// Role: implementor. The few things that every way of drawing can do.
class Target {
public:
    virtual ~Target() = default;
    virtual void segment(Cell from, Cell to) = 0;
    /// Covers everything between two corners, both included, whatever was there before.
    virtual void clear(Cell low, Cell high) = 0;
    /// Where the edges of a shape meet.
    virtual void corner(Cell place) = 0;
};

/// Role: concrete implementor. Characters; whatever lies outside the canvas is cut off.
class TextCanvas : public Target {
public:
    /// Throws std::invalid_argument unless both are from 1 to 1000.
    TextCanvas(int columns, int rows);
    void segment(Cell from, Cell to) override;
    void clear(Cell low, Cell high) override;
    void corner(Cell place) override { put(place.column, place.row, '+'); }
    std::string text() const;

private:
    void put(int column, int row, char mark);

    int columns_;
    int rows_;
    std::vector<std::string> lines_;
    trace::Life life_{"a text canvas"};
};

/// Role: concrete implementor. An SVG picture; the viewer cuts off what lies outside.
class SvgPicture : public Target {
public:
    SvgPicture(int columns, int rows);  ///< the same limits
    void segment(Cell from, Cell to) override;
    void clear(Cell low, Cell high) override;
    void corner(Cell) override {}  // the lines meet by themselves
    std::string text() const;

private:
    int columns_;
    int rows_;
    std::string elements_;
    trace::Life life_{"an SVG picture"};
};

/// Role: abstraction. Has a target and may get another one while the program runs.
class Shape {
public:
    explicit Shape(Target& target) : target_(&target) {}
    virtual ~Shape() = default;

    /// The target is not owned: it belongs to whoever wants to see the picture, and has to live longer.
    void set_target(Target& target) { target_ = &target; }
    virtual void draw() const = 0;

protected:
    Target& target() const { return *target_; }

private:
    Target* target_;
};

/// Role: refined abstraction. Any two opposite corners, in any order; both belong to the rectangle.
/// It covers what is behind it.
class Rectangle : public Shape {
public:
    Rectangle(Target& target, Cell a, Cell b);
    void draw() const override;

private:
    Cell low_;
    Cell high_;
};

/// Role: refined abstraction.
class Line : public Shape {
public:
    Line(Target& target, Cell from, Cell to) : Shape(target), from_(from), to_(to) {}
    void draw() const override;

private:
    Cell from_;
    Cell to_;
};

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::bridge
