#include <kit/strong.hpp>
struct Meters : kit::strong<Meters, int> {
    using strong::strong;
};
int main() { return Meters(0).value(); }
