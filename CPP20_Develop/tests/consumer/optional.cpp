#include <kit/optional.hpp>
int main() { return kit::optional<int>().value_or(0); }
