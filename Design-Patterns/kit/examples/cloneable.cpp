#include <patternkit/cloneable.hpp>

#include <iostream>
#include <string>
#include <vector>

struct Animal {
    virtual ~Animal() = default;
    virtual std::string says() const = 0;
};
struct Dog : Animal {
    std::string says() const override { return name + " barks"; }
    std::string name = "Rex";
};
struct Cat : Animal {
    std::string says() const override { return "a cat says nothing"; }
};

int main() {
    std::vector<patternkit::Cloneable<Animal>> animals = {Dog(), Cat()};
    const std::vector<patternkit::Cloneable<Animal>> copies = animals;  // copies the animals, not pointers to them
    dynamic_cast<Dog&>(*animals.front()).name = "Bella";
    std::cout << animals.front()->says() << '\n';
    for (const auto& animal : copies) std::cout << animal->says() << '\n';
}
