#include <kit/hash.hpp>
#include <kit/optional.hpp>
int main() { return std::hash<kit::optional<int>>{}(1) == std::hash<int>{}(1) ? 0 : 1; }
