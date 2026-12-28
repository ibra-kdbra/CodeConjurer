// Compiled once for each MISTAKE_...; only the one with MISTAKE_none may succeed.

#include "behavioral/visitor.hpp"
#include "creational/prototype.hpp"
#include "creational/singleton.hpp"

#include <patternkit/signal.hpp>

using namespace patterns;

#ifdef MISTAKE_second_singleton
singleton::Settings second;
#endif

#ifdef MISTAKE_copied_singleton
auto copied = singleton::Settings::instance();
#endif

/// Counts shapes, but does not know groups.
class Counter : public visitor::ShapeVisitor {
public:
    int count = 0;
    void visit(const visitor::Circle&) override { ++count; }
    void visit(const visitor::Box&) override { ++count; }
#ifndef MISTAKE_forgotten_shape
    void visit(const visitor::Group& group) override {
        for (const auto& shape : group.shapes()) shape->accept(*this);
    }
#endif
};
Counter counter;

int count(const visitor::ShapeData& shape) {
    return std::visit(visitor::Overloaded{
                          [](const visitor::CircleData&) { return 1; },
                          [](const Rectangle&) { return 1; },
#ifndef MISTAKE_forgotten_variant
                          [](const visitor::GroupData& group) { return static_cast<int>(group.shapes.size()); },
#endif
                      },
                      shape);
}

#ifdef MISTAKE_sliced_wagon
void copy_through_the_base(const prototype::CatalogueWagon& wagon) { prototype::CatalogueWagon copy(wagon); }
#endif

#ifdef MISTAKE_moved_argument
patternkit::Signal<int&&> only_one_could_take_it;
#endif
