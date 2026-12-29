#include <kit/stream.hpp>
#include <kit/tuple.hpp>
#include <iostream>
int main() { return std::cout << kit::tuple(1, 'y') << '\n' ? 0 : 1; }
