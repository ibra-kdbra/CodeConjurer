#include <kit/sorted.hpp>
int main() { return kit::sorted_set<int>(2, 1).contains(1) ? 0 : 1; }
