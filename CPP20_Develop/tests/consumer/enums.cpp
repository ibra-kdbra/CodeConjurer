#include <kit/enums.hpp>
KIT_ENUM(Fruit, int, Apple, Pear);
int main() { return kit::describe(Fruit::Pear) == "Pear (1)" ? 0 : 1; }
