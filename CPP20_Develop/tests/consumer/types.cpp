#include <kit/types.hpp>
static_assert(kit::count_of(kit::type_list<int, char>{}) == 2);
int main() {}
