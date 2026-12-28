#include <patternkit/factory_registry.hpp>

#include <gtest/gtest.h>

namespace {

using patternkit::FactoryRegistry;
using patternkit::UnknownKey;

struct Shape {
    virtual ~Shape() = default;
    virtual int area() const = 0;
};
struct Box : Shape {
    Box(int width_, int height_) : width(width_), height(height_) {
        if (width < 0) throw std::range_error("negative");
    }
    int area() const override { return width * height; }
    int width;
    int height;
};

TEST(FactoryRegistryTest, CreatesByKey) {
    FactoryRegistry<Shape(int, int)> registry;
    registry.add<Box>("box");
    registry.add("square", [](int side, int) { return std::make_unique<Box>(side, side); });
    EXPECT_EQ(registry.create("box", 2, 3)->area(), 6);
    EXPECT_EQ(registry.create(std::string("square"), 2, 3)->area(), 4);
    EXPECT_EQ(registry.keys(), (std::vector<std::string>{"box", "square"}));
    EXPECT_EQ(registry.size(), 2U);
    EXPECT_TRUE(registry.contains("box"));
    EXPECT_FALSE(registry.contains("bo"));
}

TEST(FactoryRegistryTest, RegisteringTwiceIsAnError) {
    FactoryRegistry<Shape(int, int)> registry;
    registry.add<Box>("box");
    EXPECT_THROW(registry.add("box", [](int, int) { return nullptr; }), std::invalid_argument);
    EXPECT_THROW(registry.add<Box>("box"), std::invalid_argument);
    EXPECT_THROW(registry.add("empty", nullptr), std::invalid_argument);
    EXPECT_EQ(registry.size(), 1U);
    EXPECT_EQ(registry.create("box", 2, 3)->area(), 6);  // still the first one
}

TEST(FactoryRegistryTest, UnknownKeysAndFailures) {
    FactoryRegistry<Shape(int, int)> registry;
    registry.add<Box>("box");
    try {
        registry.create("ball", 1, 1);
        FAIL();
    } catch (const UnknownKey& error) {
        EXPECT_STREQ(error.what(), "nothing is registered under \"ball\"");
    }
    EXPECT_THROW(registry.create("box", -1, 1), std::range_error);
    EXPECT_TRUE(registry.remove("box"));
    EXPECT_FALSE(registry.remove("box"));
    EXPECT_THROW(registry.create("box", 1, 1), UnknownKey);
    EXPECT_TRUE(registry.keys().empty());
}

TEST(FactoryRegistryTest, AFunctionMayReplaceItself) {
    // For instance one that loads the real function at the first use. What it has captured has to live until its end.
    FactoryRegistry<Shape()> registry;
    const std::string captured = "a text that is too long to be stored without extra memory";
    registry.add("box", [&registry, captured] {
        registry.remove("box");
        registry.add("box", [] { return std::make_unique<Box>(1, 1); });
        return std::make_unique<Box>(static_cast<int>(captured.size()), 1);
    });
    EXPECT_EQ(registry.create("box")->area(), static_cast<int>(captured.size()));
    EXPECT_EQ(registry.create("box")->area(), 1);
}

TEST(FactoryRegistryTest, CopiesOfARegistryAreIndependent) {
    FactoryRegistry<Box()> registry;
    registry.add("box", [height = 0]() mutable { return std::make_unique<Box>(1, ++height); });
    EXPECT_EQ(registry.create("box")->area(), 1);
    auto copy = registry;
    EXPECT_EQ(registry.create("box")->area(), 2);
    EXPECT_EQ(registry.create("box")->area(), 3);
    EXPECT_EQ(copy.create("box")->area(), 2);  // counts on its own
    copy.remove("box");
    EXPECT_TRUE(registry.contains("box"));
    copy = registry;
    EXPECT_EQ(copy.create("box")->area(), 4);
    const auto moved = std::move(copy);
    EXPECT_EQ(moved.size(), 1U);
}

enum class Kind { small, large };

TEST(FactoryRegistryTest, AnyKeyAndNoArguments) {
    FactoryRegistry<Shape(), Kind> registry;
    registry.add(Kind::large, [] { return std::make_unique<Box>(9, 9); });
    registry.add(Kind::small, [] { return std::make_unique<Box>(1, 1); });
    EXPECT_EQ(registry.create(Kind::large)->area(), 81);
    EXPECT_EQ(registry.keys(), (std::vector<Kind>{Kind::small, Kind::large}));
    registry.remove(Kind::small);
    EXPECT_THROW(registry.create(Kind::small), UnknownKey);
}

struct Holder {
    Holder(std::unique_ptr<int> number_, int& counter) : number(std::move(number_)) { ++counter; }
    std::unique_ptr<int> number;
};

TEST(FactoryRegistryTest, ArgumentsAreHandedOnWithoutCopies) {
    FactoryRegistry<Holder(std::unique_ptr<int>, int&), int> registry;
    registry.add<Holder>(1);
    int counter = 0;
    EXPECT_EQ(*registry.create(1, std::make_unique<int>(5), counter)->number, 5);
    EXPECT_EQ(counter, 1);
}

}  // namespace
