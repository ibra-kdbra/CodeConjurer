#include <patternkit/factory_registry.hpp>

#include <iostream>

struct Shape {
    virtual ~Shape() = default;
    virtual double area() const = 0;
};
struct Square : Shape {
    explicit Square(double side_) : side(side_) {}
    double area() const override { return side * side; }
    double side;
};
struct Disc : Shape {
    explicit Disc(double radius_) : radius(radius_) {}
    double area() const override { return 3.14159 * radius * radius; }
    double radius;
};

int main() {
    patternkit::FactoryRegistry<Shape(double)> shapes;  // created from one number, found by a std::string
    shapes.add<Square>("square");
    shapes.add("disc", [](double diameter) { return std::make_unique<Disc>(diameter / 2); });

    for (const std::string& name : shapes.keys()) std::cout << name << ": " << shapes.create(name, 2)->area() << '\n';
    try {
        shapes.create("star", 2);
    } catch (const patternkit::UnknownKey& error) {
        std::cout << error.what() << '\n';
    }
}
