#include "visitor.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <iomanip>
#include <ostream>
#include <sstream>
#include <stdexcept>

namespace patterns::visitor {

namespace {

constexpr double pi = 3.14159265358979323846;

// Both forms use these, so that only the way to them differs.

double circle_area(double radius) { return pi * radius * radius; }

Rectangle circle_bounds(Point centre, double radius) {
    return Rectangle::from_corners(centre - Point{radius, radius}, centre + Point{radius, radius});
}

std::string circle_svg(Point centre, double radius, std::size_t depth) {
    return std::string(2 * depth, ' ') + "<circle cx=\"" + text::number(centre.x) + "\" cy=\"" + text::number(centre.y) +
           "\" r=\"" + text::number(radius) + "\"/>\n";
}

std::string box_svg(const Rectangle& area, std::size_t depth) {
    return std::string(2 * depth, ' ') + "<rect x=\"" + text::number(area.left()) + "\" y=\"" +
           text::number(area.bottom()) + "\" width=\"" + text::number(area.width()) + "\" height=\"" +
           text::number(area.height()) + "\"/>\n";
}

}  // namespace

Circle::Circle(Point centre_, double radius_) : centre(centre_), radius(radius_) {
    if (!(radius >= 0)) throw std::invalid_argument("the radius of a circle must not be negative");
}

void Group::add(std::unique_ptr<const Shape> shape) {
    if (shape == nullptr) throw std::invalid_argument("there is no shape to add");
    shapes_.push_back(std::move(shape));
}

void AreaVisitor::visit(const Circle& circle) {
    trace::say("area: a circle");
    area_ += circle_area(circle.radius);
}
void AreaVisitor::visit(const Box& box) {
    trace::say("area: a rectangle");
    area_ += box.area.width() * box.area.height();
}
void AreaVisitor::visit(const Group& group) {
    const trace::Step step("area: a group of ", group.shapes().size());
    for (const auto& shape : group.shapes()) shape->accept(*this);
}

void BoundsVisitor::visit(const Circle& circle) {
    trace::say("bounds: a circle");
    bounds_ = bounds_.united(circle_bounds(circle.centre, circle.radius));
}
void BoundsVisitor::visit(const Box& box) {
    trace::say("bounds: a rectangle");
    bounds_ = bounds_.united(box.area);
}
void BoundsVisitor::visit(const Group& group) {
    const trace::Step step("bounds: a group of ", group.shapes().size());
    for (const auto& shape : group.shapes()) shape->accept(*this);
}

void SvgVisitor::visit(const Circle& circle) { svg_ += circle_svg(circle.centre, circle.radius, depth_); }
void SvgVisitor::visit(const Box& box) { svg_ += box_svg(box.area, depth_); }
void SvgVisitor::visit(const Group& group) {
    svg_ += std::string(2 * depth_, ' ') + "<g>\n";
    ++depth_;
    for (const auto& shape : group.shapes()) shape->accept(*this);
    --depth_;
    svg_ += std::string(2 * depth_, ' ') + "</g>\n";
}

double area(const ShapeData& shape) {
    return std::visit(Overloaded{
                          [](const CircleData& circle) { return circle_area(circle.radius); },
                          [](const Rectangle& box) { return box.width() * box.height(); },
                          [](const GroupData& group) {
                              double sum = 0;
                              for (const ShapeData& part : group.shapes) sum += area(part);
                              return sum;
                          },
                      },
                      shape);
}

Rectangle bounds(const ShapeData& shape) {
    return std::visit(Overloaded{
                          [](const CircleData& circle) { return circle_bounds(circle.centre, circle.radius); },
                          [](const Rectangle& box) { return box; },
                          [](const GroupData& group) {
                              Rectangle all;
                              for (const ShapeData& part : group.shapes) all = all.united(bounds(part));
                              return all;
                          },
                      },
                      shape);
}

std::string svg(const ShapeData& shape, std::size_t depth) {
    return std::visit(Overloaded{
                          [depth](const CircleData& circle) { return circle_svg(circle.centre, circle.radius, depth); },
                          [depth](const Rectangle& box) { return box_svg(box, depth); },
                          [depth](const GroupData& group) {
                              std::string all = std::string(2 * depth, ' ') + "<g>\n";
                              for (const ShapeData& part : group.shapes) all += svg(part, depth + 1);
                              return all + std::string(2 * depth, ' ') + "</g>\n";
                          },
                      },
                      shape);
}

std::vector<Option> options() {
    return {Option::number("radius", "radius of the circle", {0, 1000}).with_default("2")};
}

void run(const Options& options, Console& console) {
    const auto radius = static_cast<double>(options.number("radius"));
    const Rectangle wall = Rectangle::from_size({0, 0}, 6, 4);
    const Rectangle door = Rectangle::from_size({1, 0}, 1, 2.5);

    auto house = std::make_unique<Group>();
    house->add(std::make_unique<Box>(wall));
    house->add(std::make_unique<Box>(door));
    Group picture;
    picture.add(std::move(house));
    picture.add(std::make_unique<Circle>(Point{9, 7}, radius));

    // The visitor remembers the result, because accept() is the same for all visitors and returns nothing.
    AreaVisitor area_visitor;
    picture.accept(area_visitor);
    BoundsVisitor bounds_visitor;
    picture.accept(bounds_visitor);
    SvgVisitor svg_visitor;
    picture.accept(svg_visitor);

    const ShapeData data = GroupData{{GroupData{{wall, door}}, CircleData{{9, 7}, radius}}};
    const auto print = [&](const char* form, double size, const Rectangle& around) {
        std::ostringstream line;  // so that std::fixed does not remain in force for the output of others
        line << form << "area " << std::fixed << std::setprecision(2) << size << ", bounds " << around.origin()
             << " to " << around.far_corner() << '\n';
        console.out << line.str();
    };
    print("double dispatch: ", area_visitor.area(), bounds_visitor.bounds());
    print("std::variant:    ", area(data), bounds(data));
    console.out << "svg, the same from both: " << (svg_visitor.svg() == svg(data) ? "yes" : "no") << '\n'
                << svg_visitor.svg();
}

}  // namespace patterns::visitor
