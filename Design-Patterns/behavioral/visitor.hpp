#pragma once

#include "common/geometry.hpp"
#include "common/lesson.hpp"

#include <memory>
#include <string>
#include <variant>
#include <vector>

/// Visitor: new computations over shapes, without a change in the shapes. Twice: the classic form and std::variant.
namespace patterns::visitor {

// --- The classic form: two virtual calls find the function for the type of shape and the type of visitor. ---

class Circle;
class Box;
class Group;

/// Role: visitor. One function for each shape; a visitor that forgets one stays abstract and cannot be created.
class ShapeVisitor {
public:
    virtual ~ShapeVisitor() = default;
    virtual void visit(const Circle& circle) = 0;
    virtual void visit(const Box& box) = 0;
    virtual void visit(const Group& group) = 0;
};

/// Role: element.
class Shape {
public:
    virtual ~Shape() = default;
    virtual void accept(ShapeVisitor& visitor) const = 0;
};

/// Roles: concrete elements. They know their data and nothing about any computation.
class Circle : public Shape {
public:
    Circle(Point centre_, double radius_);  ///< throws std::invalid_argument for a negative radius
    void accept(ShapeVisitor& visitor) const override { visitor.visit(*this); }
    const Point centre;
    const double radius;
};

class Box : public Shape {
public:
    explicit Box(Rectangle area_) : area(area_) {}
    void accept(ShapeVisitor& visitor) const override { visitor.visit(*this); }
    const Rectangle area;
};

class Group : public Shape {
public:
    void add(std::unique_ptr<const Shape> shape);  ///< throws std::invalid_argument for null
    const std::vector<std::unique_ptr<const Shape>>& shapes() const { return shapes_; }
    void accept(ShapeVisitor& visitor) const override { visitor.visit(*this); }

private:
    std::vector<std::unique_ptr<const Shape>> shapes_;
};

/// Role: concrete visitor. Overlapping shapes count twice.
class AreaVisitor : public ShapeVisitor {
public:
    double area() const { return area_; }
    void visit(const Circle& circle) override;
    void visit(const Box& box) override;
    void visit(const Group& group) override;

private:
    double area_ = 0;
};

/// Role: concrete visitor. The smallest rectangle around everything; empty for an empty group.
class BoundsVisitor : public ShapeVisitor {
public:
    const Rectangle& bounds() const { return bounds_; }
    void visit(const Circle& circle) override;
    void visit(const Box& box) override;
    void visit(const Group& group) override;

private:
    Rectangle bounds_;
};

/// Role: concrete visitor. Elements of an SVG picture; groups become <g>.
class SvgVisitor : public ShapeVisitor {
public:
    const std::string& svg() const { return svg_; }
    void visit(const Circle& circle) override;
    void visit(const Box& box) override;
    void visit(const Group& group) override;

private:
    std::string svg_;
    std::size_t depth_ = 0;
};

// --- The same with std::variant: plain data, free functions, no base class. ---

struct CircleData {
    Point centre;
    double radius;
};
struct GroupData;
using ShapeData = std::variant<CircleData, Rectangle, GroupData>;
struct GroupData {
    std::vector<ShapeData> shapes;
};

/// Puts lambdas together into one function object. A type that none of them takes is an error of the compiler.
template <class... Functions>
struct Overloaded : Functions... {
    using Functions::operator()...;
};
template <class... Functions>
Overloaded(Functions...) -> Overloaded<Functions...>;

double area(const ShapeData& shape);
Rectangle bounds(const ShapeData& shape);
std::string svg(const ShapeData& shape, std::size_t depth = 0);

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::visitor
