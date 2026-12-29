#include <kit/variant.hpp>
int main()
{
    return kit::variant<int, char>(0).visit([](auto each) { return static_cast<int>(each); });
}
