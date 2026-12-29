#include <kit/text.hpp>
int main() { return kit::concat("a", 1).str() == "a1" ? 0 : 1; }
