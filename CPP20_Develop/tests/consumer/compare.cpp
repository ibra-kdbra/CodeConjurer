#include <kit/compare.hpp>
#include <kit/optional.hpp>
int main() { return kit::optional<int>(1) == 1 ? 0 : 1; }
