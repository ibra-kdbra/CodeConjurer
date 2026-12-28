#include "behavioral/visitor.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <type_traits>

namespace {

using namespace patterns::visitor;
using patterns::Point;
using patterns::Rectangle;

/// A new visitor; the shapes know nothing of it.
class DepthVisitor : public ShapeVisitor {
public:
    int deepest = 0;
    void visit(const Circle&) override {}
    void visit(const Box&) override {}
    void visit(const Group& group) override {
        ++depth_;
        deepest = std::max(deepest, depth_);
        for (const auto& shape : group.shapes()) shape->accept(*this);
        --depth_;
    }

private:
    int depth_ = 0;
};

class ForgetsGroups : public ShapeVisitor {
    void visit(const Circle&) override {}
    void visit(const Box&) override {}
};
static_assert(std::is_abstract_v<ForgetsGroups>, "a visitor that forgets a shape cannot be created");

Rectangle square(double left, double side) { return Rectangle::from_size({left, 0}, side, side); }

template <class Visitor>
Visitor visited(const Shape& shape) {
    Visitor visitor;
    shape.accept(visitor);
    return visitor;
}

TEST(VisitorTest, SingleShapes) {
    EXPECT_DOUBLE_EQ(visited<AreaVisitor>(Circle({1, 1}, 2)).area(), 4 * std::acos(-1.0));
    EXPECT_DOUBLE_EQ(visited<AreaVisitor>(Box(square(1, 3))).area(), 9);
    EXPECT_EQ(visited<BoundsVisitor>(Circle({1, 1}, 2)).bounds(), Rectangle::from_corners({-1, -1}, {3, 3}));
    EXPECT_EQ(visited<SvgVisitor>(Box(square(1, 3))).svg(), "<rect x=\"1\" y=\"0\" width=\"3\" height=\"3\"/>\n");
    EXPECT_THROW(Circle({0, 0}, -1), std::invalid_argument);
    EXPECT_THROW(Circle({0, 0}, std::nan("")), std::invalid_argument);
}

TEST(VisitorTest, EmptyAndNestedGroups) {
    Group outer;
    EXPECT_EQ(visited<AreaVisitor>(outer).area(), 0);
    EXPECT_TRUE(visited<BoundsVisitor>(outer).bounds().empty());
    EXPECT_EQ(visited<SvgVisitor>(outer).svg(), "<g>\n</g>\n");

    auto inner = std::make_unique<Group>();
    inner->add(std::make_unique<Box>(square(10, 2)));
    inner->add(std::make_unique<Group>());
    outer.add(std::move(inner));
    outer.add(std::make_unique<Box>(square(0, 1)));
    EXPECT_EQ(visited<AreaVisitor>(outer).area(), 5);
    EXPECT_EQ(visited<BoundsVisitor>(outer).bounds(), Rectangle::from_corners({0, 0}, {12, 2}));
    EXPECT_EQ(visited<DepthVisitor>(outer).deepest, 3);
    EXPECT_THROW(outer.add(nullptr), std::invalid_argument);
}

TEST(VisitorTest, BothFormsAgree) {
    Group classic;
    auto inner = std::make_unique<Group>();
    inner->add(std::make_unique<Circle>(Point{5, 5}, 1.5));
    classic.add(std::move(inner));
    classic.add(std::make_unique<Box>(square(-3, 2)));
    const ShapeData data = GroupData{{GroupData{{CircleData{{5, 5}, 1.5}}}, square(-3, 2)}};

    EXPECT_DOUBLE_EQ(visited<AreaVisitor>(classic).area(), area(data));
    EXPECT_EQ(visited<BoundsVisitor>(classic).bounds(), bounds(data));
    EXPECT_EQ(visited<SvgVisitor>(classic).svg(), svg(data));
    EXPECT_EQ(area(GroupData{}), 0);
    EXPECT_TRUE(bounds(GroupData{}).empty());
    EXPECT_EQ(svg(GroupData{}), "<g>\n</g>\n");
}

}  // namespace
